// BLE link handling: advertising data, new links, the phone and Mac links, the HCI and SM events.
#include "bt_internal.h"

#include <string.h>

#include "audio_out.h"
#include "log.h"
#include "vol_ramp.h"

// The name is set at build time (PROBE_BT_NAME): “MINI iPod” in the music firmware, “pico-debug” in the debug one.
#ifndef PROBE_BT_NAME
#define PROBE_BT_NAME "MINI iPod"
#endif
uint8_t scan_resp[31];
uint8_t scan_resp_len;
void build_scan_resp(void) {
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

bt_state_t st = ST_OFF;
hci_con_handle_t con = HCI_CON_HANDLE_INVALID;      // phone (AMS)
hci_con_handle_t log_con = HCI_CON_HANDLE_INVALID;  // Mac: log and console over the Nordic UART service
bool log_sub;                                       // Mac subscribed to the log (notifications enabled)
// Address of the phone for A2DP (IPICO-203): the identity address of the LE pairing record of `con`, taken when the
// AMS service is found on it (a Mac has no AMS). CTKD stores the Classic key under this same address (sm.c).
bd_addr_t phone_addr;
bool phone_addr_ok;
bool con_is_phone;  // AMS was found on `con` (IPICO-203): until then `con` is only the first secured link, maybe the Mac

// New connections: whose they are — phone or Mac — is not clear yet (up to two: phone and Mac can connect almost simultaneously;
// One variable lost the first connection, and the phone was not recognized (bug B4).
#define CAND_MAX 2
hci_con_handle_t cands[CAND_MAX] = {HCI_CON_HANDLE_INVALID, HCI_CON_HANDLE_INVALID};
uint32_t cand_deadline[CAND_MAX];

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
void cand_remove(hci_con_handle_t h) {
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

// The phone's link state goes back to "no phone" (disconnect, or `con` turned out not to be the phone).
void phone_reset(void) {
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
void con_not_phone(void) {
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
void remember_phone_addr(void) {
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

void hci_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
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
