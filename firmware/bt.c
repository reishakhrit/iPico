// Bluetooth LE for probe: Pico declares itself "MINI iPod" with a request from Apple Media Service (AMS),
// iPhone pairs with the passkey (IPICO-203: PROBE_BT_PASSKEY, entered on the phone; no pairing without it), with bonding;
// Pico as GATT client subscribes to AMS:
// Player (state, position), Queue (track number, count), Track (artist, album, title, etc.)
// duration) → ext_player and notifications to the car; car buttons → AMS Remote Command.
// Modeled on ancs_client.c from BTstack. Classic Bluetooth carries only the sound (A2DP sink, a2dp.c); no hands-free.
#include "bt.h"
#include "bt_codes.h"

#include <string.h>

#include "a2dp.h"
#include "audio_out.h"
#include "ams.h"
#include "ancs.h"
#include "car_order.h"
#include "radio_wait.h"
#include "ble/gatt-service/nordic_spp_service_server.h"
#include "btstack.h"
#include "ext.h"
#include "log.h"
#include "pico/cyw43_arch.h"
#include "usbmode.h"
#include "vol_ramp.h"

#include "bt_profile.h"  // Generated from bt_profile.gatt (profile_data)

// UUID in order of BTstack (most significant byte first)
static const uint8_t uuid_ams[16] = {0x89, 0xD3, 0x50, 0x2B, 0x0F, 0x36, 0x43, 0x3A,
                                     0x8E, 0xF4, 0xC5, 0x02, 0xAD, 0x55, 0xF8, 0xDC};
static const uint8_t uuid_remote[16] = {0x9B, 0x3C, 0x81, 0xD8, 0x57, 0xB1, 0x4A, 0x8A,
                                        0xB8, 0xDF, 0x0E, 0x56, 0xF7, 0xCA, 0x51, 0xC2};
static const uint8_t uuid_update[16] = {0x2F, 0x7C, 0xAB, 0xCE, 0x80, 0x8D, 0x41, 0x1F,
                                        0x9A, 0x0C, 0xBB, 0x92, 0xBA, 0x96, 0xC1, 0x02};
static const uint8_t uuid_attr[16] = {0xC6, 0xB2, 0xF3, 0x8C, 0x23, 0xAB, 0x46, 0xD8,
                                      0xA6, 0xAB, 0xA3, 0xA8, 0x70, 0xBB, 0xD5, 0xD7};
// ANCS (IPICO-196): service 7905F431-B5CE-4E99-A40F-4B1E122D00D0, Notification Source 9FBF120D-6301-42D9-8C58-25E699A21DBD
static const uint8_t uuid_ancs_service[16] = {0x79, 0x05, 0xF4, 0x31, 0xB5, 0xCE, 0x4E, 0x99,
                                              0xA4, 0x0F, 0x4B, 0x1E, 0x12, 0x2D, 0x00, 0xD0};
static const uint8_t uuid_ancs_source[16] = {0x9F, 0xBF, 0x12, 0x0D, 0x63, 0x01, 0x42, 0xD9,
                                             0x8C, 0x58, 0x25, 0xE6, 0x99, 0xA2, 0x1D, 0xBD};

// Announcement: flags + request for the ANCS service (by it iOS shows the accessory in Settings → Bluetooth).
// Scan reply: name + AMS request. 128-bit UUID — least significant byte first.
static const uint8_t adv_data[] = {
    0x02, BLUETOOTH_DATA_TYPE_FLAGS, 0x02,
    0x11, BLUETOOTH_DATA_TYPE_LIST_OF_128_BIT_SERVICE_SOLICITATION_UUIDS,
    0xD0, 0x00, 0x2D, 0x12, 0x1E, 0x4B, 0x0F, 0xA4, 0x99, 0x4E, 0xCE, 0xB5, 0x31, 0xF4, 0x05, 0x79,
};
// The name is set at build time (PROBE_BT_NAME): “MINI iPod” in the music firmware, “pico-debug” in the debug one.
#ifndef PROBE_BT_NAME
#define PROBE_BT_NAME "MINI iPod"
#endif
static uint8_t scan_resp[31];
static uint8_t scan_resp_len;
static void build_scan_resp(void) {
    static const uint8_t ams_uuid[16] = {0xDC, 0xF8, 0x55, 0xAD, 0x02, 0xC5, 0xF4, 0x8E,
                                         0x3A, 0x43, 0x36, 0x0F, 0x2B, 0x50, 0xD3, 0x89};
    uint8_t n = (uint8_t)strlen(PROBE_BT_NAME);
    if (n > 11) n = 11;  // the 31 bytes fit the name and an AMS request (18 bytes)
    uint8_t i = 0;
    scan_resp[i++] = (uint8_t)(n + 1);
    scan_resp[i++] = BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME;
    memcpy(&scan_resp[i], PROBE_BT_NAME, n);
    i += n;
    scan_resp[i++] = 0x11;
    scan_resp[i++] = BLUETOOTH_DATA_TYPE_LIST_OF_128_BIT_SERVICE_SOLICITATION_UUIDS;
    memcpy(&scan_resp[i], ams_uuid, 16);
    i += 16;
    scan_resp_len = i;
}

// LE connection interval we request (units of 1,25 ms): 100–150 ms. Short phone and log intervals take up air time,
// and A2DP audio packets are lost (see STAT metrics: packet loss and pauses).
#define LE_INTERVAL_MIN 80
#define LE_INTERVAL_MAX 120

typedef enum {
    ST_OFF,
    ST_IDLE,           // no connection
    ST_W4_ENCRYPTION,  // a connection exists, waiting for encryption (pairing)
    ST_ANCS_SERVICE, ST_W_ANCS_SERVICE,  // ANCS (IPICO-196), before AMS: optional, a failure goes on to AMS
    ST_ANCS_CHARS, ST_W_ANCS_CHARS,
    ST_ANCS_SUB, ST_W_ANCS_SUB,
    ST_SERVICE, ST_W_SERVICE,
    ST_CHARS, ST_W_CHARS,
    ST_SUB, ST_W_SUB,
    ST_REG_PLAYER, ST_W_REG_PLAYER,
    ST_REG_QUEUE, ST_W_REG_QUEUE,
    ST_REG_TRACK, ST_W_REG_TRACK,
    ST_READY,
} bt_state_t;

static bt_state_t st = ST_OFF;
static hci_con_handle_t con = HCI_CON_HANDLE_INVALID;      // phone (AMS)
static hci_con_handle_t log_con = HCI_CON_HANDLE_INVALID;  // Mac: log and console over the Nordic UART service
static bool log_sub;                                       // Mac subscribed to the log (notifications enabled)
// Address of the phone for A2DP (IPICO-203): the identity address of the LE pairing record of `con`, taken when the
// AMS service is found on it (a Mac has no AMS). CTKD stores the Classic key under this same address (sm.c).
static bd_addr_t phone_addr;
static bool phone_addr_ok;
static bool con_is_phone;  // AMS was found on `con` (IPICO-203): until then `con` is only the first secured link, maybe the Mac
// The passkey that the phone and the Mac ask for at pairing (IPICO-203): six digits, the board "shows" it (display role).
#ifndef PROBE_BT_PASSKEY
#define PROBE_BT_PASSKEY 12345  // 012345
#endif
#define GATT_RETRY_MS 1000   // pause before a failed GATT query is repeated (IPICO-203: it was repeated at every pass)
#define GATT_RETRY_MAX 10    // after this many failed queries in a row the phone link is closed
static uint32_t gatt_retry_at;
static uint8_t gatt_retries;
#define FORGET_DELAY_MS 1000 // bt forget: links close after this pause, so that its log line still reaches the Mac
static bool forget_pending;
static uint32_t forget_at;
// New connections: whose they are — phone or Mac — is not clear yet (up to two: phone and Mac can connect almost simultaneously;
// One variable lost the first connection, and the phone was not recognized (bug B4).
#define CAND_MAX 2
static hci_con_handle_t cands[CAND_MAX] = {HCI_CON_HANDLE_INVALID, HCI_CON_HANDLE_INVALID};
static uint32_t cand_deadline[CAND_MAX];

static int cand_find(hci_con_handle_t h) {
    for (int i = 0; i < CAND_MAX; i++)
        if (cands[i] == h && h != HCI_CON_HANDLE_INVALID) return i;
    return -1;
}
static void cand_add(hci_con_handle_t h, uint32_t deadline_ms) {
    int i = cands[0] == HCI_CON_HANDLE_INVALID ? 0 : cands[1] == HCI_CON_HANDLE_INVALID ? 1 : 0;
    cands[i] = h;
    cand_deadline[i] = deadline_ms;
}
static void cand_remove(hci_con_handle_t h) {
    int i = cand_find(h);
    if (i >= 0) cands[i] = HCI_CON_HANDLE_INVALID;
}
// Phone found: the remaining unclear connections are Mac (log); waiting for its subscription.
static void cand_rest_are_log(void) {
    for (int i = 0; i < CAND_MAX; i++) {
        if (cands[i] == HCI_CON_HANDLE_INVALID) continue;
        if (log_con == HCI_CON_HANDLE_INVALID) {
            log_con = cands[i];
            log_sub = false;
            log_line("MARK BT 0x%04X connection: log (phone already found)", log_con);
        }
        cands[i] = HCI_CON_HANDLE_INVALID;
    }
}
#define CAND_WAIT_MS 1000  // we wait this long for the log subscription before we count the connection as the phone and ask for pairing
static btstack_context_callback_registration_t nus_req;
static bool nus_req_pending;
static uint32_t nus_sent;
static bool adv_slow;  // advertising 1 s while the phone is connected (30 ms of ads took air from the sound)
static bool service_found;
static gatt_client_service_t svc;
static gatt_client_characteristic_t ch_remote, ch_update, ch_attr;
static gatt_client_notification_t notif_rc;  // RemoteCommand notifications: list of commands available now
static bool rc_subscribed;
static int cmd_in_flight = -1;               // command written to the phone, response to the write not yet received
static uint8_t chars_found;
static gatt_client_notification_t notif_update;
static gatt_client_service_t ancs_svc;                  // ANCS (IPICO-196): its service and Notification Source
static gatt_client_characteristic_t ch_ancs_src;
static gatt_client_notification_t notif_ancs;          // Notification Source values: separate listener, as notif_update
static bool ancs_found, ancs_src_found;
static ancs_calls_t calls;                             // phone calls on the phone now (IPICO-196)
static btstack_packet_callback_registration_t hci_cb, sm_cb;

// queue of actions performed from bt_task when the GATT client is free
static bool gatt_busy;
static int8_t pending_cmd = -1;           // Remote Command
static void playback_log(int state, uint32_t ms) {
    // What the phone reports in PlaybackInfo, for the bench (IPICO-190): at each change of the state, or when the position
    // differs from the box's own count by more than 1 s. Level 2 (own line); the duration and the rate are not parsed.
    static int last_state = -1;
    uint32_t board = ext_player.pos_ms;
    uint32_t diff = ms > board ? ms - board : board - ms;
    bool changed = state != last_state;
    if (!changed && diff <= 1000) return;
    static const char *const names[] = {"pause", "playing", "rewind", "forward"};
    log_line("STAT ams playback state=%d (%s) position=%lu ms, board=%lu ms%s", state,
             state >= 0 && state < 4 ? names[state] : "?", (unsigned long)ms, (unsigned long)board,
             changed ? ", state changed" : "");
    last_state = state;
}

static uint8_t fetch_ent = 0xFF, fetch_attr;  // read the truncated value to the end
static uint8_t fetch_step;                // 1 — write Entity Attribute, 2 — read
static uint8_t fetch_mask;                // truncated Track attributes still to read (bit = attribute), IPICO-203: one slot lost all but the last
static uint32_t ams_index;                // number in iPhone's queue (for reference)
static uint32_t n_updates;
static int phone_volume = -1;             // the phone's volume in permille (AMS Player Volume); -1 — not known

// Phone volume ramp with VolUp/VolDown (IPICO-130, decision of 2026-12-07). vol_adjusted_this_boot is in RAM (.bss):
// every reset (power, watchdog, bootsel) clears it, so the ramp runs at most once per power session.
static vr_t vr;
static bool vr_running;                    // a run is in progress
static bool vr_sending;                    // the command being written is the run's own
static bool vol_adjusted_this_boot;
static bool vr_a2dp_pending;               // A2DP is up for this connection and the run has not been decided yet
static bool vol_cmds_ok;                   // the last command list had VolUp and VolDown (kept whether or not a run is going)
static uint32_t vr_a2dp_at;                // time of the A2DP event (the start budget runs from it)
static const char *vr_reason_name(vr_stop_t r) {
    switch (r) {
        case VR_STOP_DONE: return "done";
        case VR_STOP_BUDGET: return "budget";
        case VR_STOP_NO_COMMANDS: return "no-commands";
        case VR_STOP_NO_VALUE: return "no-value";
        case VR_STOP_ATT: return "att";
        case VR_STOP_NO_CHANGE: return "no-change";
        case VR_STOP_EXTERNAL: return "external-change";
        case VR_STOP_OTHER_CMD: return "other-command";
        case VR_STOP_DISCONNECT: return "disconnect";
        default: return "none";
    }
}
static void vr_try_start(void);
static uint32_t pb_ms_last;        // the phone's last reported elapsed time (PlaybackInfo)
static uint32_t pb_time_last;      // when it was reported (ms since boot)
static bool pb_playing;            // the phone reported playing
// Car order module (IPICO-191): the radio's commands become AMS commands one at a time; see car_order.h.
static car_order_t order;
// Radio Toggle, Play and Pause that arrive while an order runs wait here, in arrival order (IPICO-191); the rules are in radio_wait.h.
static radio_wait_t radio_wait;
static uint32_t stream_change_ms;   // time of the phone's last A2DP stream change (IPICO-190)
static bool stream_change_seen;

void bt_note_stream_change(void) {
    stream_change_ms = to_ms_since_boot(get_absolute_time());
    stream_change_seen = true;
}
static void vr_emit(const vr_out_t *o) {
    if (o->log_start) log_line("MARK VOL ramp start value=%ld target=%ld", (long)vr.value, (long)vr.target);
    if (o->log_baseline)
        log_line("MARK VOL baseline value=%ld fallback=%d", (long)o->from, vr.baseline_fallback ? 1 : 0);
    if (o->log_step)
        log_line("MARK VOL step %s from=%ld to=%ld dt-ms=%lu step=%ld", o->to > o->from ? "up" : "down", (long)o->from,
                 (long)o->to, (unsigned long)o->dt_ms, (long)vr.step);
    if (o->send) {
        vr_sending = true;
        bt_send_command(o->send);
        vr_sending = false;
    }
    if (o->log_stop) {
        log_line("MARK VOL ramp stop reason=%s value=%ld steps=%lu", vr_reason_name(vr.reason), (long)vr.value,
                 (unsigned long)vr.steps);
        vr_running = false;
    }
}
static void vr_feed(vr_event_t ev, int32_t value) {
    if (!vr_running) return;
    vr_out_t o;
    vr_event(&vr, ev, value, to_ms_since_boot(get_absolute_time()), &o);
    vr_emit(&o);
}
static bool autoplay;                     // Play when iPod mode is switched on (bt autoplay on)

// Position of the phone now (for the order module): elapsed from its last PlaybackInfo plus the time since (IPICO-191).
static uint32_t order_pos(uint32_t now) {
    return ams_est_position(pb_ms_last, pb_time_last, now, pb_playing);
}

// The generation of the order command written to the phone and not yet answered; the ATT answer must carry it (IPICO-191 review).
static bool order_cmd_waiting;     // an order command waits in pending_cmd for its write
static uint32_t order_cmd_gen;     // its generation
static int8_t order_cmd_code;      // its command (AMS_CMD_NEXT or AMS_CMD_PREV), to know it in pending_cmd (IPICO-197)
static uint32_t cmd_in_flight_gen; // the generation of cmd_in_flight

// Applies one result of the order module: 27 01, the radio's final ACKs, the AMS writes, and the log lines (IPICO-191).
static void order_apply(const co_out_t *o) {
    iap_ctx_t *ctx = usbmode_iap();
    if (o->ignored) log_line("MARK EXT back select ignored: 27 01 with number %lu again", (unsigned long)o->number);
    if (o->dropped) log_line("MARK EXT radio order dropped: the queue of %u is full", (unsigned)CO_QUEUE_MAX);
    if (o->send_27_01) ext_set_track(ctx, o->number, 0);
    if (o->ack_arrival) ext_track_settled_last(ctx);  // the command that just arrived (ignored, dropped, no-op)
    for (uint8_t i = 0; i < o->settled; i++) ext_track_settled(ctx);  // completed earlier orders, oldest first
    ext_player.index = co_current(&order);  // the radio's index queries see the target of the order
    if (o->unsent_gen != 0 && order_cmd_waiting && order_cmd_gen == o->unsent_gen) {
        // the order's command timed out before its write: it must not be written later (IPICO-197).
        // Another command may have taken the pending slot since (bt_send_command overwrites it): that one stays.
        if (pending_cmd == order_cmd_code) pending_cmd = -1;
        order_cmd_waiting = false;
    }
    if (o->send != CO_CMD_NONE) {
        const uint8_t cmd = o->send == CO_CMD_NEXT ? AMS_CMD_NEXT : AMS_CMD_PREV;
        if (!bt_send_command(cmd)) {  // the phone is not ready: the command fails at once (confirmed 0)
            const uint32_t now = to_ms_since_boot(get_absolute_time());
            co_out_t f = co_att_ack(&order, false, order_pos(now), now);
            order_apply(&f);
        } else {
            order_cmd_waiting = true;
            order_cmd_code = (int8_t)cmd;
            order_cmd_gen = co_inflight_gen(&order);
        }
    }
}

// Phone disconnect: the order module is cleared; every order still owed its final ACK is answered (IPICO-191).
static void order_apply_reset(void) {
    co_out_t o = co_reset(&order, co_current(&order));
    order_apply(&o);
}

// Radio Toggle, Play and Pause: sent now when no order runs and nothing waits, otherwise kept in arrival order (IPICO-191).
static void radio_media_cmd(uint8_t cmd) {
    switch (rw_add(&radio_wait, cmd, co_busy(&order), co_queue_len(&order))) {
    case RW_SEND_NOW:
        bt_send_command(cmd);
        break;
    case RW_DROPPED:
        log_line("MARK EXT radio command dropped: the wait of %u is full", (unsigned)RADIO_WAIT_MAX);
        break;
    default:  // RW_WAITING
        break;
    }
}

// Sends the next waiting radio command when the order module is idle and the link has no command pending.
static void radio_wait_flush(void) {
    if (!rw_can_flush(&radio_wait, co_busy(&order), co_queue_len(&order), pending_cmd >= 0 || cmd_in_flight >= 0)) return;
    bt_send_command(rw_pop(&radio_wait));
}

// Called from bt_task: the order's 6 s title wait and the waiting radio commands (IPICO-191).
static void order_tick(void) {
    const uint32_t now = to_ms_since_boot(get_absolute_time());
    co_out_t o = co_tick(&order, order_pos(now), now);
    order_apply(&o);
    radio_wait_flush();
}

static void gatt_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size);

// Autostart: Play — only when the head unit has switched on iPod mode (car ignition on, iPod source)
// The phone is connected; once for each time the mode is turned on. Otherwise the phone will play in your pocket.
// when the car is opened.
static bool autoplay_done;
static void try_autoplay(void) {
    if (!autoplay || autoplay_done || !ext_player.ext_mode || st != ST_READY) return;
    autoplay_done = true;
    vr_feed(VR_EV_OTHER_CMD, AMS_CMD_PLAY);
    pending_cmd = AMS_CMD_PLAY;  // The last-played app will be started.
    log_line("MARK BT autoplay: Play (iPod mode enabled)");
}

static void apply(const ams_update_t *u) {
    iap_ctx_t *ctx = usbmode_iap();
    n_updates++;
    if (u->entity == AMS_ENT_TRACK) {
        switch (u->attr) {
            case AMS_TRACK_ARTIST: ext_set_text('a', u->text); break;
            case AMS_TRACK_ALBUM: ext_set_text('l', u->text); break;
            case AMS_TRACK_TITLE:
                if (strcmp(ext_player.title, u->text) != 0) {
                    // the same track sent with another form of its title keeps the index and the position (IPICO-190)
                    const bool new_track = title_is_new_track(ext_player.title, u->text);
                    ext_set_text('t', u->text);
                    if (!new_track) break;
                    // Song change: the order module decides the number and the 27 01 (IPICO-191)
                    const uint32_t now = to_ms_since_boot(get_absolute_time());
                    co_out_t o = co_title(&order, order_pos(now), now);
                    order_apply(&o);
                }
                break;
            case AMS_TRACK_DURATION: ext_set_len(u->ms); break;
            default: break;
        }
        if (u->truncated && u->attr <= AMS_TRACK_TITLE) fetch_mask |= (uint8_t)(1u << u->attr);  // read the full value later
    } else if (u->entity == AMS_ENT_PLAYER && u->attr == AMS_PLAYER_PLAYBACK_INFO && u->state >= 0) {
        playback_log(u->state, u->ms);
        pb_ms_last = u->ms;
        pb_time_last = to_ms_since_boot(get_absolute_time());
        pb_playing = u->state == 1 || u->state >= 2;
        ext_set_pos(u->ms);
        ext_set_state(ctx, u->state == 1 || u->state >= 2 ? 1 : 2);
    } else if (u->entity == AMS_ENT_QUEUE && u->attr == AMS_QUEUE_INDEX) {
        ams_index = u->number;  // for reference only: the numbering for the car is kept by Pico
    } else if (u->entity == AMS_ENT_PLAYER && u->attr == AMS_PLAYER_VOLUME && u->permille >= 0) {
        vr_feed(VR_EV_VALUE, u->permille);
        if (u->permille != phone_volume) {
            phone_volume = u->permille;
            audio_out_set_phone_volume(phone_volume);
            log_line("MARK AMS phone volume=%d permille", phone_volume);
        }
    }
    log_line("MARK BT AMS %u/%u%s \"%s\"", u->entity, u->attr, u->truncated ? "(truncated)" : "", u->text);
}

// The next step of the connection to AMS (called from bt_task when GATT is free).
static void step(void) {
    uint8_t err = 0;
    const bt_state_t before = st;
    switch (st) {
        case ST_ANCS_SERVICE:  // IPICO-196: the ANCS service, then its Notification Source, then the subscription
            // a new connection starts with no ANCS handle: an old value must not match the notifications of AMS
            memset(&ch_ancs_src, 0, sizeof ch_ancs_src);
            ancs_found = false;
            err = gatt_client_discover_primary_services_by_uuid128(gatt_handler, con, uuid_ancs_service);
            st = ST_W_ANCS_SERVICE;
            break;
        case ST_ANCS_CHARS:
            ancs_src_found = false;
            err = gatt_client_discover_characteristics_for_service(gatt_handler, con, &ancs_svc);
            st = ST_W_ANCS_CHARS;
            break;
        case ST_ANCS_SUB:
            gatt_client_listen_for_characteristic_value_updates(&notif_ancs, gatt_handler, con, &ch_ancs_src);
            err = gatt_client_write_client_characteristic_configuration(
                gatt_handler, con, &ch_ancs_src, GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION);
            st = ST_W_ANCS_SUB;
            break;
        case ST_SERVICE:
            service_found = false;
            err = gatt_client_discover_primary_services_by_uuid128(gatt_handler, con, uuid_ams);
            st = ST_W_SERVICE;
            break;
        case ST_CHARS:
            chars_found = 0;
            rc_subscribed = false;
            err = gatt_client_discover_characteristics_for_service(gatt_handler, con, &svc);
            st = ST_W_CHARS;
            break;
        case ST_SUB:
            gatt_client_listen_for_characteristic_value_updates(&notif_update, gatt_handler, con, &ch_update);
            err = gatt_client_write_client_characteristic_configuration(
                gatt_handler, con, &ch_update, GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION);
            st = ST_W_SUB;
            break;
        case ST_REG_PLAYER:
            err = gatt_client_write_value_of_characteristic(gatt_handler, con, ch_update.value_handle,
                                                            sizeof(ams_sub_player), (uint8_t *)ams_sub_player);
            st = ST_W_REG_PLAYER;
            break;
        case ST_REG_QUEUE:
            err = gatt_client_write_value_of_characteristic(gatt_handler, con, ch_update.value_handle,
                                                            sizeof(ams_sub_queue), (uint8_t *)ams_sub_queue);
            st = ST_W_REG_QUEUE;
            break;
        case ST_REG_TRACK:
            err = gatt_client_write_value_of_characteristic(gatt_handler, con, ch_update.value_handle,
                                                            sizeof(ams_sub_track), (uint8_t *)ams_sub_track);
            st = ST_W_REG_TRACK;
            break;
        default:
            return;
    }
    if (err && before >= ST_ANCS_SERVICE && before <= ST_ANCS_SUB) {
        log_line("MARK BT ANCS subscription failed: GATT query error 0x%02X (%s)", err, bt_status_name(err));
        st = ST_SERVICE;  // ANCS is optional: the connection goes on to AMS
    } else if (err) {
        log_line("MARK BT GATT query error 0x%02X (%s) in step %d", err, bt_status_name(err), st);
        st = (bt_state_t)(st - 1);  // retry after a pause
        gatt_retry_at = to_ms_since_boot(get_absolute_time()) + GATT_RETRY_MS;
        if (++gatt_retries >= GATT_RETRY_MAX) {
            log_line("MARK BT GATT query error %u times in a row: phone link closed", (unsigned)gatt_retries);
            gatt_retries = 0;
            gap_disconnect(con);
        }
    } else {
        gatt_retries = 0;
        gatt_busy = true;
    }
}

static const char *ams_cmd_name(uint8_t c) {
    static const char *n[] = {"Play", "Pause", "Toggle", "Next", "Prev", "VolUp", "VolDown", "Repeat", "Shuffle", "SkipFwd", "SkipBack", "Like", "Dislike", "Bookmark"};
    return c < sizeof n / sizeof n[0] ? n[c] : "?";
}

// The phone's link state goes back to "no phone" (disconnect, or `con` turned out not to be the phone).
static void phone_reset(void) {
    vr_feed(VR_EV_DISCONNECT, 0);
    phone_addr_ok = false;  // A2DP does not call anybody until the phone is identified again
    con_is_phone = false;
    vr_a2dp_pending = false;
    vol_cmds_ok = false;
    con = HCI_CON_HANDLE_INVALID;
    phone_volume = -1;  // the next connection reports it again
    audio_out_set_phone_volume(-1);
    st = ST_IDLE;
    gatt_busy = false;
    gatt_retries = 0;
    pending_cmd = -1;
    order_cmd_waiting = false;  // the order module restarts its generations (co_reset): nothing of it waits
    cmd_in_flight = -1;
    fetch_ent = 0xFF;
    fetch_mask = 0;
    order_apply_reset();  // the order and its queue end with the link: their final ACKs go out (IPICO-191)
    rw_clear(&radio_wait);
    ancs_calls_reset(&calls);  // the calls of this phone are gone with the link (IPICO-196)
    memset(&ch_ancs_src, 0, sizeof ch_ancs_src);  // and so is its Notification Source handle
}

// `con` has no AMS: it is not the phone (the Mac secured its link first). It becomes the log link, and the next
// secured link is checked for AMS (IPICO-203). Without the move the Mac kept the phone's place for the whole session.
static void con_not_phone(void) {
    hci_con_handle_t h = con;
    phone_reset();
    if (log_con == HCI_CON_HANDLE_INVALID || log_con == h) {
        log_con = h;
        log_sub = false;
        log_line("MARK BT 0x%04X has no AMS: it is the log link, waiting for the phone", h);
    } else {
        log_line("MARK BT 0x%04X has no AMS and the log link is taken: disconnected", h);
        gap_disconnect(h);
    }
}

// A link encrypted with a key made without the passkey (an old pairing): its record goes, the link closes (IPICO-203).
static void reject_unauthenticated(hci_con_handle_t h) {
    int idx = sm_le_device_index(h);
    if (idx >= 0) {
        int type;
        bd_addr_t a;
        le_device_db_info(idx, &type, a, NULL);
        gap_drop_link_key_for_bd_addr(a);  // its Classic key came from the same pairing (CTKD)
        le_device_db_remove(idx);
    }
    log_line("MARK BT 0x%04X paired without the passkey: its pairing erased, link closed", h);
    gap_disconnect(h);
}

// The AMS service is found on `con`: it is the phone. Its address goes to A2DP (bt_phone_addr).
static void remember_phone_addr(void) {
    con_is_phone = true;
    cand_rest_are_log();  // the phone is found: the other new links are the Mac (IPICO-203: decided by AMS, not by who encrypts first)
    int idx = sm_le_device_index(con);
    if (idx < 0) {
        log_line("MARK BT phone has no pairing record: A2DP waits");
        return;
    }
    int type;
    le_device_db_info(idx, &type, phone_addr, NULL);
    phone_addr_ok = true;
    log_line("MARK BT phone identified by AMS: %s", bd_addr_to_str(phone_addr));
}

static void gatt_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)packet_type;
    (void)channel;
    // every GATT client event carries its connection at bytes 2..3: a late answer to a link that is no longer `con`
    // (it turned out to be the Mac, IPICO-203) must not move the state of the phone's link
    if (size < 4 || little_endian_read_16(packet, 2) != con) return;
    switch (hci_event_packet_get_type(packet)) {
        case GATT_EVENT_SERVICE_QUERY_RESULT:
            if (st == ST_W_ANCS_SERVICE) {
                gatt_event_service_query_result_get_service(packet, &ancs_svc);
                ancs_found = true;
                break;
            }
            gatt_event_service_query_result_get_service(packet, &svc);
            service_found = true;
            break;
        case GATT_EVENT_CHARACTERISTIC_QUERY_RESULT: {
            gatt_client_characteristic_t c;
            gatt_event_characteristic_query_result_get_characteristic(packet, &c);
            if (!memcmp(c.uuid128, uuid_remote, 16)) ch_remote = c, chars_found |= 1;
            else if (!memcmp(c.uuid128, uuid_update, 16)) ch_update = c, chars_found |= 2;
            else if (!memcmp(c.uuid128, uuid_attr, 16)) ch_attr = c, chars_found |= 4;
            else if (!memcmp(c.uuid128, uuid_ancs_source, 16)) ch_ancs_src = c, ancs_src_found = true;
            break;
        }
        case GATT_EVENT_NOTIFICATION: {
            ams_update_t u;
            if (ch_ancs_src.value_handle != 0 && gatt_event_notification_get_value_handle(packet) == ch_ancs_src.value_handle) {  // IPICO-196: a call or another notification
                ancs_note_t note;
                const uint8_t *v = gatt_event_notification_get_value(packet);
                const uint16_t n = gatt_event_notification_get_value_length(packet);
                if (ancs_parse(v, n, &note)) {
                    ancs_calls_apply(&calls, &note);
                    log_line("STAT ANCS %s flags=0x%02X category=%u (%s) uid=%lu", ancs_event_name(note.event), note.flags,
                             note.category, ancs_category_name(note.category), (unsigned long)note.uid);
                }
                break;
            }
            if (gatt_event_notification_get_value_handle(packet) == ch_remote.value_handle) {  // phone reports which commands are available now
                const uint8_t *v = gatt_event_notification_get_value(packet);
                uint16_t n = gatt_event_notification_get_value_length(packet);
                char b[160];
                int len = 0;
                for (uint16_t i = 0; i < n && len < (int)sizeof b - 24; i++) len += snprintf(b + len, sizeof b - (size_t)len, "%u=%s ", v[i], ams_cmd_name(v[i]));
                log_line("MARK BT AMS Available commands (%u): %s", n, n ? b : "the list is empty");
                vol_cmds_ok = memchr(v, VR_CMD_VOLUP, n) && memchr(v, VR_CMD_VOLDOWN, n);
                vr_feed(VR_EV_COMMANDS, vol_cmds_ok ? 1 : 0);
                break;
            }
            if (gatt_event_notification_get_value_handle(packet) == ch_update.value_handle &&
                ams_parse_update(gatt_event_notification_get_value(packet),
                                 gatt_event_notification_get_value_length(packet), &u))
                apply(&u);
            break;
        }
        case GATT_EVENT_CHARACTERISTIC_VALUE_QUERY_RESULT: {  // The full value after Entity Attribute
            ams_update_t u;
            uint8_t buf[3 + 200];
            uint16_t n = gatt_event_characteristic_value_query_result_get_value_length(packet);
            if (n > 200) n = 200;
            buf[0] = fetch_ent;
            buf[1] = fetch_attr;
            buf[2] = 0;
            memcpy(buf + 3, gatt_event_characteristic_value_query_result_get_value(packet), n);
            if (ams_parse_update(buf, 3u + n, &u)) apply(&u);
            fetch_ent = 0xFF;
            break;
        }
        case GATT_EVENT_QUERY_COMPLETE: {
            gatt_busy = false;
            uint8_t att = gatt_event_query_complete_get_att_status(packet);
            switch (st) {
                case ST_W_ANCS_SERVICE:  // IPICO-196: ANCS is optional, a missing part ends it and the connection goes on to AMS
                    if (!ancs_found) {
                        log_line("MARK BT ANCS subscription failed: no ANCS service on iPhone");
                        st = ST_SERVICE;
                    } else {
                        st = ST_ANCS_CHARS;
                    }
                    break;
                case ST_W_ANCS_CHARS:
                    if (!ancs_src_found) {
                        log_line("MARK BT ANCS subscription failed: no Notification Source characteristic");
                        st = ST_SERVICE;
                    } else {
                        st = ST_ANCS_SUB;
                    }
                    break;
                case ST_W_ANCS_SUB:
                    if (att) {
                        log_line("MARK BT ANCS subscription failed: ATT status 0x%02X (%s)", att, att_status_name(att));
                    } else {
                        log_line("MARK BT ANCS subscribed to Notification Source");
                    }
                    st = ST_SERVICE;
                    break;
                case ST_W_SERVICE:
                    if (!service_found) {
                        con_not_phone();
                    } else {
                        remember_phone_addr();
                        st = ST_CHARS;
                    }
                    break;
                case ST_W_CHARS:
                    log_line("MARK BT AMS characteristics: %s%s%s", chars_found & 1 ? "RemoteCommand " : "",
                             chars_found & 2 ? "EntityUpdate " : "", chars_found & 4 ? "EntityAttribute" : "");
                    st = (chars_found & 2) ? ST_SUB : ST_IDLE;
                    break;
                case ST_W_SUB: st = ST_REG_PLAYER; break;
                case ST_W_REG_PLAYER: st = ST_REG_QUEUE; break;
                case ST_W_REG_QUEUE: st = ST_REG_TRACK; break;
                case ST_W_REG_TRACK:
                    st = ST_READY;
                    log_line("MARK BT AMS is connected: names and buttons work");
                    try_autoplay();  // first: a pending autoplay blocks the volume run through the command slot
                    vr_try_start();
                    // AMS needs rare exchanges: request a long connection interval, so as not to take air time from the sound (A2DP)
                    gap_request_connection_parameter_update(con, LE_INTERVAL_MIN, LE_INTERVAL_MAX, 0, 600);
                    break;
                default: break;
            }
            if (cmd_in_flight >= 0 && st == ST_READY) {
                log_line("MARK BT AMS response to %d (%s): ATT status 0x%02X (%s)%s", cmd_in_flight, ams_cmd_name((uint8_t)cmd_in_flight), att, att_status_name(att), att ? "- phone rejected." : "- accepted");
                if (cmd_in_flight == VR_CMD_VOLUP || cmd_in_flight == VR_CMD_VOLDOWN) vr_feed(VR_EV_ACK, att);
                // the phone has answered a command of the car order: the next one goes out, or the order completes (IPICO-191)
                if (cmd_in_flight == AMS_CMD_NEXT || cmd_in_flight == AMS_CMD_PREV) {
                    const uint32_t now = to_ms_since_boot(get_absolute_time());
                    co_out_t o = co_att_ack_gen(&order, att == 0, cmd_in_flight_gen, order_pos(now), now);  // a stale answer counts for nothing
                    order_apply(&o);
                }
                cmd_in_flight = -1;
            } else if (att) {
                log_line("MARK BT ATT status 0x%02X (%s)", att, att_status_name(att));
            }
            break;
        }
        default:
            break;
    }
}

static void hci_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET) return;
    switch (hci_event_packet_get_type(packet)) {
        case BTSTACK_EVENT_STATE:
            if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING) {
                bd_addr_t a;
                gap_local_bd_addr(a);
                log_line("MARK BT on, address %s, advertised as \"%s\"", bd_addr_to_str(a), PROBE_BT_NAME);
                st = ST_IDLE;
            }
            break;
        case HCI_EVENT_META_GAP:
            if (hci_event_gap_meta_get_subevent_code(packet) == GAP_SUBEVENT_LE_CONNECTION_COMPLETE) {
                hci_con_handle_t h = gap_subevent_le_connection_complete_get_connection_handle(packet);
                if (con != HCI_CON_HANDLE_INVALID && con_is_phone) {
                    // a phone is already there: it is a Mac (log); we ask for nothing, we wait for the log subscription
                    log_con = h;
                    log_sub = false;
                    log_line("MARK BT 0x%04X connection: log (phone is already connected)", h);
                } else {
                    // Whose link is it? Mac subscribes to the log at once; the phone starts encryption itself (if paired).
                    // or does nothing — then after CAND_WAIT_MS we ask for pairing
                    cand_add(h, to_ms_since_boot(get_absolute_time()) + CAND_WAIT_MS);
                    log_line("MARK BT 0x%04X connection: waiting for encryption or log subscription", h);
                }
            }
            break;
        case HCI_EVENT_ENCRYPTION_CHANGE:
        case HCI_EVENT_ENCRYPTION_CHANGE_V2: {
            hci_con_handle_t h = hci_event_encryption_change_get_connection_handle(packet);
            if (!hci_event_encryption_change_get_encryption_enabled(packet)) break;
            if (gap_get_connection_type(h) != GAP_CONNECTION_LE) break;  // Classic links: a2dp.c
            if (!gap_authenticated(h)) {  // IPICO-203: only a key made with the passkey lets a device in
                reject_unauthenticated(h);
                break;
            }
            if (con == HCI_CON_HANDLE_INVALID && cand_find(h) >= 0) {
                // the first secured new link is checked for AMS: the phone has it, the Mac does not (IPICO-203)
                con = h;
                cand_remove(h);
                gatt_busy = false;
                st = ST_W4_ENCRYPTION;
            }
            if (h == con && st == ST_W4_ENCRYPTION) {
                log_line("MARK BT encryption enabled, looking for AMS");
                st = ST_ANCS_SERVICE;  // ANCS first (IPICO-196), then AMS
            }
            break;
        }
        case HCI_EVENT_DISCONNECTION_COMPLETE: {
            hci_con_handle_t h = hci_event_disconnection_complete_get_connection_handle(packet);
            uint8_t why = hci_event_disconnection_complete_get_reason(packet);
            if (h == con) {
                log_line("MARK BT phone disconnected (cause 0x%02X %s)", why, bt_status_name(why));
                phone_reset();
            } else if (h == log_con) {
                log_line("MARK BT Mac disconnected (cause 0x%02X %s)", why, bt_status_name(why));
                log_con = HCI_CON_HANDLE_INVALID;
                log_sub = false;
                nus_req_pending = false;
                log_ble_attach(false);
            } else if (cand_find(h) >= 0) {
                log_line("MARK BT 0x%04X communication closed pending investigation (cause 0x%02X %s)", h, why, bt_status_name(why));
                cand_remove(h);
            }
            break;
        }
        case HCI_EVENT_LE_META:
            if (hci_event_le_meta_get_subevent_code(packet) == HCI_SUBEVENT_LE_CONNECTION_UPDATE_COMPLETE) {
                log_line("MARK BT connection parameters 0x%04X: interval %u (×1,25 ms), latency %u, status 0x%02X (%s)",
                         hci_subevent_le_connection_update_complete_get_connection_handle(packet),
                         hci_subevent_le_connection_update_complete_get_conn_interval(packet),
                         hci_subevent_le_connection_update_complete_get_conn_latency(packet),
                         hci_subevent_le_connection_update_complete_get_status(packet),
                         bt_status_name(hci_subevent_le_connection_update_complete_get_status(packet)));
            }
            break;
        case SM_EVENT_JUST_WORKS_REQUEST:  // pairing without the passkey: not allowed (IPICO-203)
            sm_bonding_decline(sm_event_just_works_request_get_handle(packet));
            log_line("MARK BT pairing without the passkey declined");
            break;
        case SM_EVENT_PASSKEY_DISPLAY_NUMBER:
            log_line("MARK BT pairing 0x%04X: the device asks for the passkey", sm_event_passkey_display_number_get_handle(packet));
            break;
        case SM_EVENT_PAIRING_COMPLETE:
            log_line("MARK BT pairing: status 0x%02X (%s)", sm_event_pairing_complete_get_status(packet),
                     bt_status_name(sm_event_pairing_complete_get_status(packet)));
            break;
        case SM_EVENT_REENCRYPTION_COMPLETE:
            log_line("MARK BT re-encryption: status 0x%02X (%s)", sm_event_reencryption_complete_get_status(packet),
                     bt_status_name(sm_event_reencryption_complete_get_status(packet)));
            break;
        default:
            break;
    }
}

// Nordic UART service: Mac subscribes to TX (notifications) — that is the “log”; writes to RX are console commands.
static void nus_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel;
    if (packet_type == RFCOMM_DATA_PACKET) {
        log_inject(packet, size);
        return;
    }
    if (packet_type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != HCI_EVENT_GATTSERVICE_META) return;
    switch (hci_event_gattservice_meta_get_subevent_code(packet)) {
        case GATTSERVICE_SUBEVENT_SPP_SERVICE_CONNECTED: {
            hci_con_handle_t h = gattservice_subevent_spp_service_connected_get_con_handle(packet);
            if (h == con && con_is_phone) break;  // phone does not request the log
            if (h == con) phone_reset();          // the Mac had taken the phone's place before AMS was checked (IPICO-203)
            cand_remove(h);
            log_con = h;
            log_sub = true;
            nus_req_pending = false;
            log_ble_attach(true);
            log_line("MARK BT Bluetooth log: Mac subscribed (connection 0x%04X)", h);
            gap_request_connection_parameter_update(h, LE_INTERVAL_MIN, LE_INTERVAL_MAX, 0, 600);
            break;
        }
        case GATTSERVICE_SUBEVENT_SPP_SERVICE_DISCONNECTED:
            if (gattservice_subevent_spp_service_disconnected_get_con_handle(packet) == log_con) {
                log_sub = false;
                nus_req_pending = false;
                log_ble_attach(false);
            }
            break;
        default: break;
    }
}

static void nus_can_send(void *ctx) {
    (void)ctx;
    nus_req_pending = false;
    if (log_con == HCI_CON_HANDLE_INVALID || !log_sub) return;
    uint16_t mtu = att_server_get_mtu(log_con);
    uint16_t max = mtu > 3 ? mtu - 3 : 20;
    if (max > 240) max = 240;
    uint8_t chunk[240];
    uint16_t n = log_ble_read(chunk, max);
    if (n && !nordic_spp_service_server_send(log_con, chunk, n)) nus_sent += n;
}

bool bt_init(void) {
    co_init(&order, ext_player.total);
    if (cyw43_arch_init()) {
        log_line("MARK BT error: cyw43_arch_init");
        return false;
    }
    l2cap_init();
    sm_init();
    // IPICO-203: pairing only with the passkey. The board "shows" a fixed passkey (it has no display: the number is
    // PROBE_BT_PASSKEY), the phone or the Mac asks the user to type it. Just Works is not accepted.
    sm_set_io_capabilities(IO_CAPABILITY_DISPLAY_ONLY);
    sm_set_authentication_requirements(SM_AUTHREQ_SECURE_CONNECTION | SM_AUTHREQ_BONDING | SM_AUTHREQ_MITM_PROTECTION);
    sm_set_accepted_stk_generation_methods(SM_STK_GENERATION_METHOD_PASSKEY);
    sm_use_fixed_passkey_in_display_role(PROBE_BT_PASSKEY);
    att_server_init(profile_data, NULL, NULL);
    nordic_spp_service_server_init(nus_handler);
    nus_req.callback = &nus_can_send;
    gatt_client_init();
    a2dp_start();  // sound over Bluetooth Classic (A2DP sink)

    hci_cb.callback = hci_handler;
    hci_add_event_handler(&hci_cb);
    sm_cb.callback = hci_handler;
    sm_add_event_handler(&sm_cb);

    gap_set_max_number_peripheral_connections(2);  // phone + Mac: advertising continues after the first link
    bd_addr_t null_addr = {0};
    gap_advertisements_set_params(0x0030, 0x0030, 0, 0, null_addr, 0x07, 0x00);
    gap_advertisements_set_data(sizeof(adv_data), (uint8_t *)adv_data);
    build_scan_resp();
    gap_scan_response_set_data(scan_resp_len, scan_resp);
    gap_advertisements_enable(1);
    hci_power_control(HCI_POWER_ON);
    return true;
}

void bt_task(void) {
    cyw43_arch_poll();
    a2dp_task();
    vr_try_start();  // retries "command-pending" and "not-ready" until the budget is used
    vr_feed(VR_EV_TICK, 0);
    order_tick();
    if (st != ST_OFF) {
        bool want_slow = con != HCI_CON_HANDLE_INVALID;
        if (want_slow != adv_slow) {
            adv_slow = want_slow;
            bd_addr_t null_addr = {0};
            uint16_t iv = want_slow ? 0x0640 : 0x0030;  // 1000 ms / 30 ms
            gap_advertisements_set_params(iv, iv, 0, 0, null_addr, 0x07, 0x00);
            log_line("MARK BT advertising %s (%u ms)", want_slow ? "slow" : "fast", want_slow ? 1000u : 30u);
        }
    }
    // a new link while no link is being checked for AMS: one already secured with the passkey is checked at once;
    // one from which neither encryption nor a log subscription came within CAND_WAIT_MS is asked to pair (IPICO-203)
    for (int i = 0; i < CAND_MAX && con == HCI_CON_HANDLE_INVALID; i++) {
        hci_con_handle_t h = cands[i];
        if (h == HCI_CON_HANDLE_INVALID) continue;
        bool secured = gap_encryption_key_size(h) > 0 && gap_authenticated(h);
        if (!secured && (int32_t)(to_ms_since_boot(get_absolute_time()) - cand_deadline[i]) < 0) continue;
        con = h;
        cands[i] = HCI_CON_HANDLE_INVALID;
        gatt_busy = false;
        if (secured) {
            log_line("MARK BT 0x%04X connection secured, looking for AMS", con);
            st = ST_ANCS_SERVICE;
        } else {
            log_line("MARK BT 0x%04X connection — phone, encryption request", con);
            st = ST_W4_ENCRYPTION;
            sm_request_pairing(con);
        }
    }
    // bt forget: the links close after its log line has gone out
    if (forget_pending && (int32_t)(to_ms_since_boot(get_absolute_time()) - forget_at) >= 0) {
        forget_pending = false;
        if (con != HCI_CON_HANDLE_INVALID) gap_disconnect(con);
        if (log_con != HCI_CON_HANDLE_INVALID) gap_disconnect(log_con);
        for (int i = 0; i < CAND_MAX; i++)
            if (cands[i] != HCI_CON_HANDLE_INVALID) gap_disconnect(cands[i]);
        a2dp_disconnect_all();
    }
    // log to Mac: in portions the size of the MTU, when the radio is ready
    if (log_con != HCI_CON_HANDLE_INVALID && log_sub && !nus_req_pending && log_ble_pending()) {
        nus_req_pending = true;
        nordic_spp_service_server_request_can_send_now(&nus_req, log_con);
    }
    if (st == ST_OFF || con == HCI_CON_HANDLE_INVALID || gatt_busy) return;
    if ((int32_t)(to_ms_since_boot(get_absolute_time()) - gatt_retry_at) < 0) return;  // pause after a failed query
    if (st == ST_READY && fetch_ent == 0xFF && fetch_mask && (chars_found & 4)) {  // next truncated attribute
        uint8_t a = 0;
        while (!(fetch_mask & (1u << a))) a++;
        fetch_mask &= (uint8_t)~(1u << a);
        fetch_ent = AMS_ENT_TRACK;
        fetch_attr = a;
        fetch_step = 1;
    }
    if (st == ST_READY) {
        if (!rc_subscribed && (chars_found & 1)) {  // once after connecting: subscribe to the list of available commands
            gatt_client_listen_for_characteristic_value_updates(&notif_rc, gatt_handler, con, &ch_remote);
            if (!gatt_client_write_client_characteristic_configuration(gatt_handler, con, &ch_remote, GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION)) {
                gatt_busy = true;
                rc_subscribed = true;
                log_line("MARK BT AMS subscription to the list of available commands");
            }
        } else if (pending_cmd >= 0 && (chars_found & 1) && ancs_call_active(&calls)) {
            // IPICO-196: a phone call runs (ANCS): the command is not written to the phone, so the music does not play into the call.
            // A volume command counts as refused (the ramp stops); a car order command ends by its own 6 s timeout.
            log_line("STAT ANCS call active: command %d (%s) not sent", pending_cmd, ams_cmd_name((uint8_t)pending_cmd));
            if (pending_cmd == VR_CMD_VOLUP || pending_cmd == VR_CMD_VOLDOWN) vr_feed(VR_EV_ACK, 1);
            pending_cmd = -1;
        } else if (pending_cmd >= 0 && (chars_found & 1)) {
            // BTstack remembers the data pointer and can send later (radio is busy): the buffer must live after leaving the function.
            // (Previously, there was a local variable here: phone could get a junk byte instead of a command code.)
            static uint8_t cmd_buf;
            cmd_buf = (uint8_t)pending_cmd;
            pending_cmd = -1;
            if (!gatt_client_write_value_of_characteristic(gatt_handler, con, ch_remote.value_handle, 1, &cmd_buf)) {
                gatt_busy = true;
                cmd_in_flight = cmd_buf;
                if (order_cmd_waiting && (cmd_buf == AMS_CMD_NEXT || cmd_buf == AMS_CMD_PREV)) {
                    // the 6 s ATT timer starts at the real write (IPICO-191 review)
                    order_cmd_waiting = false;
                    cmd_in_flight_gen = order_cmd_gen;
                    co_written(&order, order_cmd_gen, to_ms_since_boot(get_absolute_time()));
                }
                log_line("MARK BT command to phone %u", cmd_buf);
            } else if (cmd_buf == VR_CMD_VOLUP || cmd_buf == VR_CMD_VOLDOWN) {
                log_line("MARK VOL command write failed (cmd %u): counted as refused", cmd_buf);  // a fault
                vr_feed(VR_EV_ACK, 1);
            }
        } else if (fetch_ent != 0xFF && (chars_found & 4)) {
            if (fetch_step == 1) {
                static uint8_t req[2];
                req[0] = fetch_ent;
                req[1] = fetch_attr;
                if (!gatt_client_write_value_of_characteristic(gatt_handler, con, ch_attr.value_handle, 2, req)) {
                    gatt_busy = true;
                    fetch_step = 2;
                }
            } else if (!gatt_client_read_value_of_characteristic(gatt_handler, con, &ch_attr)) {
                gatt_busy = true;
            }
        }
        return;
    }
    step();
}

bool bt_send_command(uint8_t cmd) {
    if (st != ST_READY) return false;
    if (!vr_sending) vr_feed(VR_EV_OTHER_CMD, cmd);  // a car button or autoplay: only a volume command stops the run (IPICO-190)
    pending_cmd = (int8_t)cmd;
    return true;
}

// A2DP established for this connection (a2dp.c): the ramp starts only if the gate allows it (IPICO-130 decision).
// Checked at A2DP up, at AMS ready and at each tick until the decision: whichever comes second starts the run.
static void vr_try_start(void) {
    if (!vr_a2dp_pending) return;
    vr_start_t d = vr_start_decision(vr_a2dp_pending, vol_adjusted_this_boot, st == ST_READY && (chars_found & 1),
                                     pending_cmd >= 0 || cmd_in_flight >= 0, vr_a2dp_at, to_ms_since_boot(get_absolute_time()));
    if (d == VR_START_WAIT) return;
    vr_a2dp_pending = false;
    if (d == VR_START_GO) {
        vol_adjusted_this_boot = true;
        vr_init(&vr, VR_TARGET_PERMILLE);
        vr.value = phone_volume;  // the last known value: used only as a fallback baseline
        vr_running = true;
        vr_feed(VR_EV_A2DP_UP, 0);
        vr_feed(VR_EV_COMMANDS, vol_cmds_ok ? 1 : 0);  // the list may have arrived before A2DP
        return;
    }
    log_line("MARK VOL ramp skipped reason=%s", d == VR_START_SKIP_ADJUSTED ? "already-this-boot"
             : d == VR_START_SKIP_BUSY ? "command-pending" : "not-ready");
}

void bt_vol_ramp_a2dp_up(void) {
    vr_a2dp_pending = true;
    vr_a2dp_at = to_ms_since_boot(get_absolute_time());
    vr_try_start();
}

void bt_vol_ramp_a2dp_down(void) {
    vr_a2dp_pending = false;
    if (vr_running) vr_feed(VR_EV_DISCONNECT, 0);
}

void bt_on_ctrl(const char *action, uint32_t arg) {
    if (!strcmp(action, "ext_on")) {
        try_autoplay();
        return;
    }
    if (!strcmp(action, "ext_off")) {
        autoplay_done = false;  // The next time the mode is turned on — auto-run again
        return;
    }
    if (!strcmp(action, "play")) radio_media_cmd(AMS_CMD_PLAY);
    else if (!strcmp(action, "pause") || !strcmp(action, "stop")) radio_media_cmd(AMS_CMD_PAUSE);
    else if (!strcmp(action, "toggle")) {
        // the radio's Toggle right after the phone's own stream change is the echo of it: nothing is sent (IPICO-190)
        const uint32_t now = to_ms_since_boot(get_absolute_time());
        if (toggle_is_echo(now, stream_change_ms, stream_change_seen)) {
            ext_player.state = ext_player.prev_state;
            log_line("STAT ctrl toggle dropped: echo of a phone stream change, %lu ms", (unsigned long)(now - stream_change_ms));
        } else {
            radio_media_cmd(AMS_CMD_TOGGLE);
        }
    }
    else if (!strcmp(action, "restart") || !strcmp(action, "next") || !strcmp(action, "track")) {
        // the radio's track commands (IPICO-191): restart = PlayControl Previous, next = PlayControl Next, track = select n
        const uint32_t now = to_ms_since_boot(get_absolute_time());
        const uint32_t pos = order_pos(now);
        co_out_t o;
        if (!strcmp(action, "restart")) o = co_radio(&order, CO_RADIO_START, 0, pos, now);
        else if (!strcmp(action, "next")) o = co_radio(&order, CO_RADIO_NEXT, 0, pos, now);
        else o = co_radio(&order, CO_RADIO_SELECT, arg, pos, now);
        order_apply(&o);
    }
}

int bt_phone_volume(void) {
    return phone_volume;
}

void bt_status(void) {
    log_line("BT state=%d con=%s ams=%s autoplay=%d updates=%lu index=%lu log_mac=%s subscription=%d sent-to-log=%lu",
             st, con == HCI_CON_HANDLE_INVALID ? "no" : "available", st == ST_READY ? "ready" : "no", autoplay,
             (unsigned long)n_updates, (unsigned long)ams_index, log_con == HCI_CON_HANDLE_INVALID ? "no" : "available",
             log_sub, (unsigned long)nus_sent);
    a2dp_status();
}

void bt_forget(void) {
    // IPICO-202: the Classic link keys (A2DP) are in flash and survive a reboot: all of them go, not only the LE ones.
    // IPICO-203: every link closes too (phone, Mac, new links, the sound link), not only the phone's LE link: a link
    // that stays up keeps its old key in use. The phone and the Mac must also forget the board on their side.
    gap_delete_all_link_keys();
    for (int i = 0; i < le_device_db_max_count(); i++) le_device_db_remove(i);
    phone_addr_ok = false;
    forget_pending = true;
    forget_at = to_ms_since_boot(get_absolute_time()) + FORGET_DELAY_MS;
    log_line("MARK BT pairing erased: all link keys (LE and Classic); all links close in 1 s");
}

bool bt_phone_addr(uint8_t out[6]) {
    if (!phone_addr_ok) return false;
    memcpy(out, phone_addr, 6);
    return true;
}

void bt_set_autoplay(bool on) { autoplay = on; }
bool bt_get_autoplay(void) { return autoplay; }
