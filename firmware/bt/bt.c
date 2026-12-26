// Bluetooth LE for probe: Pico declares itself "MINI iPod" with a request from Apple Media Service (AMS),
// iPhone pairs with the passkey (IPICO-203: PROBE_BT_PASSKEY, entered on the phone; no pairing without it), with bonding;
// Pico as GATT client subscribes to AMS:
// Player (state, position), Queue (track number, count), Track (artist, album, title, etc.)
// duration) → ext_player and notifications to the car; car buttons → AMS Remote Command.
// Modeled on ancs_client.c from BTstack. Classic Bluetooth carries only the sound (A2DP sink, a2dp.c); no hands-free.
#include "bt_internal.h"

#include <string.h>

#include "a2dp.h"
#include "ble/gatt-service/nordic_spp_service_server.h"
#include "ext.h"
#include "log.h"
#include "pico/cyw43_arch.h"

#include "bt_profile.h"  // Generated from bt_profile.gatt (profile_data)

// Announcement: flags + request for the ANCS service (by it iOS shows the accessory in Settings → Bluetooth).
// Scan reply: name + AMS request. 128-bit UUID — least significant byte first.
static const uint8_t adv_data[] = {
    0x02, BLUETOOTH_DATA_TYPE_FLAGS, 0x02,
    0x11, BLUETOOTH_DATA_TYPE_LIST_OF_128_BIT_SERVICE_SOLICITATION_UUIDS,
    0xD0, 0x00, 0x2D, 0x12, 0x1E, 0x4B, 0x0F, 0xA4, 0x99, 0x4E, 0xCE, 0xB5, 0x31, 0xF4, 0x05, 0x79,
};

// The passkey that the phone and the Mac ask for at pairing (IPICO-203): six digits, the board "shows" it (display role).
#ifndef PROBE_BT_PASSKEY
#define PROBE_BT_PASSKEY 12345  // 012345
#endif
#define FORGET_DELAY_MS 1000 // bt forget: links close after this pause, so that its log line still reaches the Mac
static bool forget_pending;
static uint32_t forget_at;

static btstack_context_callback_registration_t nus_req;
static bool adv_slow;  // advertising 1 s while the phone is connected (30 ms of ads took air from the sound)
static gatt_client_notification_t notif_rc;  // RemoteCommand notifications: list of commands available now
static btstack_packet_callback_registration_t hci_cb, sm_cb;
static uint8_t fetch_step;                // 1 — write Entity Attribute, 2 — read
static uint32_t stream_change_ms;   // time of the phone's last A2DP stream change (IPICO-190)
static bool stream_change_seen;

void bt_note_stream_change(void) {
    stream_change_ms = to_ms_since_boot(get_absolute_time());
    stream_change_seen = true;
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
