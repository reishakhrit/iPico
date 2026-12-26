// Apple Media Service (and ANCS) on the phone link: discovery, subscriptions, updates, command answers.
#include "bt_internal.h"

#include <stdio.h>
#include <string.h>

#include "audio_out.h"
#include "ext.h"
#include "log.h"
#include "usbmode.h"
#include "vol_ramp.h"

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

#define GATT_RETRY_MS 1000   // pause before a failed GATT query is repeated (IPICO-203: it was repeated at every pass)
#define GATT_RETRY_MAX 10    // after this many failed queries in a row the phone link is closed
uint32_t gatt_retry_at;
uint8_t gatt_retries;
static bool service_found;
static gatt_client_service_t svc;
gatt_client_characteristic_t ch_remote, ch_attr;
static gatt_client_characteristic_t ch_update;
bool rc_subscribed;
int cmd_in_flight = -1;               // command written to the phone, response to the write not yet received
uint8_t chars_found;
static gatt_client_notification_t notif_update;
static gatt_client_service_t ancs_svc;                  // ANCS (IPICO-196): its service and Notification Source
gatt_client_characteristic_t ch_ancs_src;
static gatt_client_notification_t notif_ancs;          // Notification Source values: separate listener, as notif_update
static bool ancs_found, ancs_src_found;
ancs_calls_t calls;                             // phone calls on the phone now (IPICO-196)

// queue of actions performed from bt_task when the GATT client is free
bool gatt_busy;
int8_t pending_cmd = -1;           // Remote Command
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

uint8_t fetch_ent = 0xFF, fetch_attr;  // read the truncated value to the end
uint8_t fetch_mask;                // truncated Track attributes still to read (bit = attribute), IPICO-203: one slot lost all but the last
uint32_t ams_index;                // number in iPhone's queue (for reference)
uint32_t n_updates;
int phone_volume = -1;             // the phone's volume in permille (AMS Player Volume); -1 — not known

uint32_t pb_ms_last;        // the phone's last reported elapsed time (PlaybackInfo)
uint32_t pb_time_last;      // when it was reported (ms since boot)
bool pb_playing;            // the phone reported playing
bool autoplay;                     // Play when iPod mode is switched on (bt autoplay on)
uint32_t cmd_in_flight_gen; // the generation of cmd_in_flight

// Autostart: Play — only when the head unit has switched on iPod mode (car ignition on, iPod source)
// The phone is connected; once for each time the mode is turned on. Otherwise the phone will play in your pocket.
// when the car is opened.
bool autoplay_done;
void try_autoplay(void) {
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
void step(void) {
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

const char *ams_cmd_name(uint8_t c) {
    static const char *n[] = {"Play", "Pause", "Toggle", "Next", "Prev", "VolUp", "VolDown", "Repeat", "Shuffle", "SkipFwd", "SkipBack", "Like", "Dislike", "Bookmark"};
    return c < sizeof n / sizeof n[0] ? n[c] : "?";
}

void gatt_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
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
