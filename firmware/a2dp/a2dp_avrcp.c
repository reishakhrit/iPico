// AVRCP target with absolute volume (IPICO-130): compiled only with PROBE_AVRCP_ABSVOL=1.
#include "a2dp_internal.h"

#include "abs_volume.h"
#include "bt_codes.h"
#include "log.h"

#if PROBE_AVRCP_ABSVOL
// AVRCP target with absolute volume (IPICO-130, build 0.9 test). After the phone connects over AVRCP we ask it for
// ABS_VOLUME_TARGET_PERCENT (80 % = 102 of 127). iOS behaviour is not confirmed: this is a bench experiment.
// Connection events come to the general handler; volume events to the target handler (BTstack avrcp.c, avrcp_target.c).
static uint16_t avrcp_cid;  // the phone's AVRCP connection, 0 — none

void avrcp_general_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != HCI_EVENT_AVRCP_META) return;
    switch (hci_event_avrcp_meta_get_subevent_code(packet)) {
        case AVRCP_SUBEVENT_CONNECTION_ESTABLISHED: {
            uint8_t status = avrcp_subevent_connection_established_get_status(packet);
            uint16_t cid = avrcp_subevent_connection_established_get_avrcp_cid(packet);
            if (status != ERROR_CODE_SUCCESS) {
                log_line("MARK AVRCP connection failed: status 0x%02X (%s)", status, bt_status_name(status));
                break;
            }
            avrcp_cid = cid;
            uint8_t abs = abs_volume_from_percent(ABS_VOLUME_TARGET_PERCENT);
            uint8_t s_event = avrcp_target_support_event(cid, AVRCP_NOTIFICATION_EVENT_VOLUME_CHANGED);
            uint8_t s_vol = avrcp_target_volume_changed(cid, abs);
            log_line("MARK AVRCP connected cid 0x%04X: volume event support status 0x%02X (%s), set absolute volume %u of 127 (%u %%) status 0x%02X (%s)",
                     cid, s_event, bt_status_name(s_event), abs, ABS_VOLUME_TARGET_PERCENT, s_vol, bt_status_name(s_vol));
            break;
        }
        case AVRCP_SUBEVENT_CONNECTION_RELEASED:
            log_line("MARK AVRCP released cid 0x%04X", avrcp_subevent_connection_released_get_avrcp_cid(packet));
            avrcp_cid = 0;
            break;
        default:
            break;
    }
}

void avrcp_target_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != HCI_EVENT_AVRCP_META) return;
    uint8_t sub = hci_event_avrcp_meta_get_subevent_code(packet);
    if (sub == AVRCP_SUBEVENT_NOTIFICATION_VOLUME_CHANGED) {  // the phone sent Set Absolute Volume (BTstack has answered it)
        uint8_t vol = avrcp_subevent_notification_volume_changed_get_absolute_volume(packet);
        log_line("MARK AVRCP phone set absolute volume %u of 127 (%u permille)", vol, (unsigned)vol * 1000u / 127u);
    } else if (sub == AVRCP_SUBEVENT_NOTIFICATION_STATE) {  // the phone registered or removed a notification
        uint8_t ns = avrcp_subevent_notification_state_get_status(packet);
        log_line("MARK AVRCP phone notification event %u %s (status 0x%02X %s)",
                 avrcp_subevent_notification_state_get_event_id(packet),
                 avrcp_subevent_notification_state_get_enabled(packet) ? "registered" : "removed", ns, bt_status_name(ns));
    } else {
        log_line("MARK AVRCP target event 0x%02X", sub);
    }
}
#endif
