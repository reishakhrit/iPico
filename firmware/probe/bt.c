// Bluetooth LE for probe: Pico declares itself "MINI iPod" with a request from Apple Media Service (AMS),
// iPhone pairs (Just Works, with bonding), Pico as GATT client subscribes to AMS:
// Player (state, position), Queue (track number, count), Track (artist, album, title, etc.)
// duration) → ext_player and notifications to the car; car buttons → AMS Remote Command.
// Modeled on ancs_client.c from BTstack. Classic Bluetooth is not used (no hands-free).
#include "bt.h"

#include <string.h>

#include "a2dp.h"
#include "audio_out.h"
#include "ams.h"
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

// Announcement: flags + request for the ANCS service (by it iOS shows the accessory in Settings → Bluetooth).
// Scan reply: name + AMS request. 128-bit UUID — least significant byte first.
static const uint8_t adv_data[] = {
    0x02, BLUETOOTH_DATA_TYPE_FLAGS, 0x06,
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
static uint32_t ams_index;                // number in iPhone's queue (for reference)
static uint32_t car_index;                // number the car knows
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
// AMS commands of one radio order (IPICO-191): sent one after another, the next one when the previous one is acknowledged.
static int ams_left;               // commands still to send
static uint8_t ams_left_cmd;       // AMS_CMD_NEXT or AMS_CMD_PREV
static int car_step;               // +1 or -1: direction of the board's last command; a title that follows it moves the number
static bool have_27_01;            // a title change (27 01) has been sent
static uint32_t last_27_01_ms;     // when the last title change was sent (the 500 ms window of a back select)
static bool ignored_27_01;         // a back select was already ignored for this 27 01
// Phone-side switches (a title without a board command) with the time of their 27 01: T of ams_cmd_plan.
#define SW_KEEP 4
static uint32_t sw_27_ms[SW_KEEP];
static bool sw_seen[SW_KEEP];
static int sw_next;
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
static uint32_t car_requested_ms;         // when the car's track command was sent (IPICO-190: car_requested expires)
static bool car_requested;                // track change was ordered by the car (waiting for a new name)
static bool autoplay;                     // Play when iPod mode is switched on (bt autoplay on)

// Track number after a step: cyclic over the fake list of total tracks (IPICO-191).
static uint32_t track_step(uint32_t from, int step) {
    int64_t n = (int64_t)from + step;
    if (ext_player.total) {
        n %= (int64_t)ext_player.total;
        if (n < 0) n += ext_player.total;
    } else if (n < 0) {
        n = 0;
    }
    return (uint32_t)n;
}

// T of ams_cmd_plan: phone-side switches whose 27 01 was sent less than 500 ms before now (wrap-safe).
static uint32_t phone_switches_recent(uint32_t now) {
    uint32_t t = 0;
    for (int i = 0; i < SW_KEEP; i++)
        if (sw_seen[i] && (uint32_t)(now - sw_27_ms[i]) < 500u) t++;
    return t;
}

// The next AMS command of the radio's order goes out; a command the board cannot send ends the order at once (IPICO-191).
static void ams_step(void) {
    ams_left--;
    car_step = ams_left_cmd == AMS_CMD_NEXT ? 1 : -1;
    car_requested = true;
    car_requested_ms = to_ms_since_boot(get_absolute_time());
    if (!bt_send_command(ams_left_cmd)) {
        ams_left = 0;
        ext_track_settled(usbmode_iap());  // no AMS response will come
    }
}

// A radio order as n AMS commands of one direction. Nothing to send: the radio's final ACK goes out at once (IPICO-190).
static void ams_order(int n, ams_plan_dir_t dir) {
    if (n <= 0 || dir == AMS_PLAN_NONE) {
        ext_track_settled(usbmode_iap());
        return;
    }
    ams_left = n;
    ams_left_cmd = dir == AMS_PLAN_NEXT ? AMS_CMD_NEXT : AMS_CMD_PREV;
    ams_step();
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
                    // Song change (IPICO-191): a title that follows a command of the board moves the number by that command;
                    // a title the phone chose by itself moves it by one, and counts as a phone-side switch for T.
                    const uint32_t now = to_ms_since_boot(get_absolute_time());
                    const bool car_ordered = car_requested && (uint32_t)(now - car_requested_ms) <= 10000u;
                    uint32_t idx;
                    if (car_ordered) {
                        idx = track_step(car_index, car_step);
                    } else {
                        idx = track_step(car_index, 1);
                        sw_27_ms[sw_next] = now;
                        sw_seen[sw_next] = true;
                        sw_next = (sw_next + 1) % SW_KEEP;
                    }
                    if (ams_left == 0) car_requested = false;  // the last command of the order has its title
                    car_index = idx;
                    have_27_01 = true;
                    last_27_01_ms = now;
                    ignored_27_01 = false;  // a new 27 01: one back select may be ignored for it
                    ext_set_track(ctx, idx, 0);  // car: 27 01 — track changed
                }
                break;
            case AMS_TRACK_DURATION: ext_set_len(u->ms); break;
            default: break;
        }
        if (u->truncated && u->attr <= AMS_TRACK_TITLE) {  // read the full value
            fetch_ent = u->entity;
            fetch_attr = u->attr;
            fetch_step = 1;
        }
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
    switch (st) {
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
    if (err) {
        log_line("MARK BT GATT query error 0x%02X in step %d", err, st);
        st = (bt_state_t)(st - 1);  // retry later
    } else {
        gatt_busy = true;
    }
}

static const char *ams_cmd_name(uint8_t c) {
    static const char *n[] = {"Play", "Pause", "Toggle", "Next", "Prev", "VolUp", "VolDown", "Repeat", "Shuffle", "SkipFwd", "SkipBack", "Like", "Dislike", "Bookmark"};
    return c < sizeof n / sizeof n[0] ? n[c] : "?";
}

static void gatt_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)packet_type;
    (void)channel;
    (void)size;
    switch (hci_event_packet_get_type(packet)) {
        case GATT_EVENT_SERVICE_QUERY_RESULT:
            gatt_event_service_query_result_get_service(packet, &svc);
            service_found = true;
            break;
        case GATT_EVENT_CHARACTERISTIC_QUERY_RESULT: {
            gatt_client_characteristic_t c;
            gatt_event_characteristic_query_result_get_characteristic(packet, &c);
            if (!memcmp(c.uuid128, uuid_remote, 16)) ch_remote = c, chars_found |= 1;
            else if (!memcmp(c.uuid128, uuid_update, 16)) ch_update = c, chars_found |= 2;
            else if (!memcmp(c.uuid128, uuid_attr, 16)) ch_attr = c, chars_found |= 4;
            break;
        }
        case GATT_EVENT_NOTIFICATION: {
            ams_update_t u;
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
                case ST_W_SERVICE:
                    if (!service_found) {
                        log_line("MARK BT no AMS service on iPhone");
                        st = ST_IDLE;
                    } else {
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
                log_line("MARK BT AMS response to %d (%s): ATT status 0x%02X%s", cmd_in_flight, ams_cmd_name((uint8_t)cmd_in_flight), att, att ? "- phone rejected." : "- accepted");
                if (cmd_in_flight == VR_CMD_VOLUP || cmd_in_flight == VR_CMD_VOLDOWN) vr_feed(VR_EV_ACK, att);
                // the phone has answered the board's track command: the next command of the radio's order goes out when it was
                // accepted; otherwise the order ends and the radio's final ACK goes out (IPICO-190, IPICO-191)
                if (cmd_in_flight == AMS_CMD_NEXT || cmd_in_flight == AMS_CMD_PREV) {
                    if (att == 0 && ams_left > 0) {
                        ams_step();
                    } else {
                        ams_left = 0;
                        ext_track_settled(usbmode_iap());
                    }
                } else if (cmd_in_flight == AMS_CMD_PLAY) {
                    ext_track_settled(usbmode_iap());
                }
                cmd_in_flight = -1;
            } else if (att) {
                log_line("MARK BT ATT status 0x%02X", att);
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
                if (con != HCI_CON_HANDLE_INVALID) {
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
        case HCI_EVENT_ENCRYPTION_CHANGE_V2:
            if (con == HCI_CON_HANDLE_INVALID && cand_find(hci_event_encryption_change_get_connection_handle(packet)) >= 0 &&
                hci_event_encryption_change_get_encryption_enabled(packet)) {
                // encrypted communication: phone (paired); other unclear connections — Mac (log)
                con = hci_event_encryption_change_get_connection_handle(packet);
                cand_remove(con);
                cand_rest_are_log();
                st = ST_W4_ENCRYPTION;
                gatt_busy = false;
            }
            if (hci_event_encryption_change_get_connection_handle(packet) != con) break;
            if (hci_event_encryption_change_get_encryption_enabled(packet) && st == ST_W4_ENCRYPTION) {
                log_line("MARK BT encryption enabled, looking for AMS");
                st = ST_SERVICE;
            }
            break;
        case HCI_EVENT_DISCONNECTION_COMPLETE: {
            hci_con_handle_t h = hci_event_disconnection_complete_get_connection_handle(packet);
            uint8_t why = hci_event_disconnection_complete_get_reason(packet);
            if (h == con) {
                log_line("MARK BT phone disconnected (cause 0x%02X)", why);
                vr_feed(VR_EV_DISCONNECT, 0);
                vr_a2dp_pending = false;
                vol_cmds_ok = false;
                con = HCI_CON_HANDLE_INVALID;
                phone_volume = -1;  // the next connection reports it again
                audio_out_set_phone_volume(-1);
                st = ST_IDLE;
                gatt_busy = false;
                pending_cmd = -1;
                cmd_in_flight = -1;
                ams_left = 0;  // the radio's order ends with the link
            } else if (h == log_con) {
                log_line("MARK BT Mac disconnected (cause 0x%02X)", why);
                log_con = HCI_CON_HANDLE_INVALID;
                log_sub = false;
                nus_req_pending = false;
                log_ble_attach(false);
            } else if (cand_find(h) >= 0) {
                log_line("MARK BT 0x%04X communication closed pending investigation (cause 0x%02X)", h, why);
                cand_remove(h);
            }
            break;
        }
        case HCI_EVENT_LE_META:
            if (hci_event_le_meta_get_subevent_code(packet) == HCI_SUBEVENT_LE_CONNECTION_UPDATE_COMPLETE) {
                log_line("MARK BT connection parameters 0x%04X: interval %u (×1,25 ms), latency %u, status 0x%02X",
                         hci_subevent_le_connection_update_complete_get_connection_handle(packet),
                         hci_subevent_le_connection_update_complete_get_conn_interval(packet),
                         hci_subevent_le_connection_update_complete_get_conn_latency(packet),
                         hci_subevent_le_connection_update_complete_get_status(packet));
            }
            break;
        case SM_EVENT_JUST_WORKS_REQUEST:
            sm_just_works_confirm(sm_event_just_works_request_get_handle(packet));
            log_line("MARK BT pairing Just Works confirmed");
            break;
        case SM_EVENT_PAIRING_COMPLETE:
            log_line("MARK BT pairing: status 0x%02X", sm_event_pairing_complete_get_status(packet));
            break;
        case SM_EVENT_REENCRYPTION_COMPLETE:
            log_line("MARK BT re-encryption: status 0x%02X", sm_event_reencryption_complete_get_status(packet));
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
            if (h == con) break;  // phone does not request the log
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
    if (cyw43_arch_init()) {
        log_line("MARK BT error: cyw43_arch_init");
        return false;
    }
    l2cap_init();
    sm_init();
    sm_set_io_capabilities(IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
    sm_set_authentication_requirements(SM_AUTHREQ_SECURE_CONNECTION | SM_AUTHREQ_BONDING);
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
    // a new connection from which no encryption nor log subscription came within CAND_WAIT_MS — phone: please pair
    for (int i = 0; i < CAND_MAX && con == HCI_CON_HANDLE_INVALID; i++) {
        if (cands[i] == HCI_CON_HANDLE_INVALID || (int32_t)(to_ms_since_boot(get_absolute_time()) - cand_deadline[i]) < 0) continue;
        con = cands[i];
        cands[i] = HCI_CON_HANDLE_INVALID;
        cand_rest_are_log();
        log_line("MARK BT 0x%04X connection — phone, encryption request", con);
        st = ST_W4_ENCRYPTION;
        gatt_busy = false;
        sm_request_pairing(con);
    }
    // log to Mac: in portions the size of the MTU, when the radio is ready
    if (log_con != HCI_CON_HANDLE_INVALID && log_sub && !nus_req_pending && log_ble_pending()) {
        nus_req_pending = true;
        nordic_spp_service_server_request_can_send_now(&nus_req, log_con);
    }
    if (st == ST_OFF || con == HCI_CON_HANDLE_INVALID || gatt_busy) return;
    if (st == ST_READY) {
        if (!rc_subscribed && (chars_found & 1)) {  // once after connecting: subscribe to the list of available commands
            gatt_client_listen_for_characteristic_value_updates(&notif_rc, gatt_handler, con, &ch_remote);
            if (!gatt_client_write_client_characteristic_configuration(gatt_handler, con, &ch_remote, GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION)) {
                gatt_busy = true;
                rc_subscribed = true;
                log_line("MARK BT AMS subscription to the list of available commands");
            }
        } else if (pending_cmd >= 0 && (chars_found & 1)) {
            // BTstack remembers the data pointer and can send later (radio is busy): the buffer must live after leaving the function.
            // (Previously, there was a local variable here: phone could get a junk byte instead of a command code.)
            static uint8_t cmd_buf;
            cmd_buf = (uint8_t)pending_cmd;
            pending_cmd = -1;
            if (!gatt_client_write_value_of_characteristic(gatt_handler, con, ch_remote.value_handle, 1, &cmd_buf)) {
                gatt_busy = true;
                cmd_in_flight = cmd_buf;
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
    if (!strcmp(action, "play")) bt_send_command(AMS_CMD_PLAY);
    else if (!strcmp(action, "pause") || !strcmp(action, "stop")) bt_send_command(AMS_CMD_PAUSE);
    else if (!strcmp(action, "toggle")) {
        // the radio's Toggle right after the phone's own stream change is the echo of it: nothing is sent (IPICO-190)
        const uint32_t now = to_ms_since_boot(get_absolute_time());
        if (toggle_is_echo(now, stream_change_ms, stream_change_seen)) {
            ext_player.state = ext_player.prev_state;
            log_line("STAT ctrl toggle dropped: echo of a phone stream change, %lu ms", (unsigned long)(now - stream_change_ms));
        } else {
            bt_send_command(AMS_CMD_TOGGLE);
        }
    }
    else if (!strcmp(action, "restart")) {
        // PlayControl Previous = "to the start of the track" (IPICO-191): the number does not change; the plan decides how many
        // AMS Previous go out (restart, or back one track from 3500 ms on).
        const uint32_t now = to_ms_since_boot(get_absolute_time());
        ams_plan_dir_t dir = AMS_PLAN_NONE;
        const int n = ams_cmd_plan(AMS_RADIO_START, 0, phone_switches_recent(now),
                                   ams_est_position(pb_ms_last, pb_time_last, now, pb_playing), &dir);
        ams_order(n, dir);
    }
    else if (!strcmp(action, "track")) {
        // car selected track N (ext.c has already made it current); diff = N - C, numbers cycle (0 … total-1):
        // last → 0 is +1, 0 → last is -1 (IPICO-191)
        const uint32_t now = to_ms_since_boot(get_absolute_time());
        const uint32_t last = ext_player.total > 1 ? ext_player.total - 1 : 0;
        int32_t diff = (int32_t)arg - (int32_t)car_index;
        if (ext_player.total > 1) {
            if (arg == car_index + 1 || (car_index == last && arg == 0)) diff = 1;
            else if (car_index + 1 == arg || (car_index == 0 && arg == last)) diff = -1;
        }
        if (ams_ignore_back_select(diff, have_27_01, now, last_27_01_ms, ignored_27_01)) {
            // a back select right after our 27 01 is not executed: 27 01 again with the board's number
            ignored_27_01 = true;
            log_line("MARK EXT back select ignored: radio %lu, board %lu, %lu ms after 27 01", (unsigned long)arg,
                     (unsigned long)car_index, (unsigned long)(now - last_27_01_ms));
            ext_set_track(usbmode_iap(), car_index, 0);  // no new 500 ms window: last_27_01_ms stays
            ext_track_settled(usbmode_iap());
        } else {
            ams_plan_dir_t dir = AMS_PLAN_NONE;
            const int n = ams_cmd_plan(AMS_RADIO_GOTO, diff, 0,
                                       ams_est_position(pb_ms_last, pb_time_last, now, pb_playing), &dir);
            ams_order(n, dir);  // the same number: n = 0, nothing is sent, the final ACK goes out at once
        }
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
    for (int i = 0; i < le_device_db_max_count(); i++) le_device_db_remove(i);
    if (con != HCI_CON_HANDLE_INVALID) gap_disconnect(con);
    log_line("MARK BT pairing erased");
}

void bt_set_autoplay(bool on) { autoplay = on; }
bool bt_get_autoplay(void) { return autoplay; }
