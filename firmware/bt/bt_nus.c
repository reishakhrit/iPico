// The console and the log over Bluetooth LE (Nordic UART service).
#include "bt_internal.h"

#include "ble/gatt-service/nordic_spp_service_server.h"
#include "log.h"

bool nus_req_pending;
uint32_t nus_sent;

// Nordic UART service: Mac subscribes to TX (notifications) — that is the “log”; writes to RX are console commands.
void nus_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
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

void nus_can_send(void *ctx) {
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
