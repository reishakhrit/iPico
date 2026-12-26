// Shared inside firmware/bt/ only: the state and the functions that more than one bt_*.c file uses.
// Everything else stays static in its own file; the public API is bt.h.
#ifndef BT_INTERNAL_H
#define BT_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>

#include "ams.h"
#include "ancs.h"
#include "bt.h"
#include "bt_codes.h"
#include "btstack.h"
#include "car_order.h"
#include "pico/time.h"
#include "radio_wait.h"
#include "vol_ramp.h"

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

// New connections: whose they are — phone or Mac — is not clear yet (up to two: phone and Mac can connect almost simultaneously;
// One variable lost the first connection, and the phone was not recognized (bug B4).
#define CAND_MAX 2

// bt_link.c
extern uint8_t scan_resp[31];
extern uint8_t scan_resp_len;
extern bt_state_t st;
extern hci_con_handle_t con;
extern hci_con_handle_t log_con;
extern bool log_sub;
extern bd_addr_t phone_addr;
extern bool phone_addr_ok;
extern bool con_is_phone;
extern hci_con_handle_t cands[CAND_MAX];
extern uint32_t cand_deadline[CAND_MAX];
void build_scan_resp(void);
void cand_remove(hci_con_handle_t h);
void phone_reset(void);
void con_not_phone(void);
void remember_phone_addr(void);
void hci_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size);

// bt_ams.c
extern uint32_t gatt_retry_at;
extern uint8_t gatt_retries;
extern gatt_client_characteristic_t ch_remote, ch_attr;
extern bool rc_subscribed;
extern int cmd_in_flight;
extern uint8_t chars_found;
extern gatt_client_characteristic_t ch_ancs_src;
extern ancs_calls_t calls;
extern bool gatt_busy;
extern int8_t pending_cmd;
extern uint8_t fetch_ent, fetch_attr;
extern uint8_t fetch_mask;
extern uint32_t ams_index;
extern uint32_t n_updates;
extern int phone_volume;
extern uint32_t pb_ms_last;
extern uint32_t pb_time_last;
extern bool pb_playing;
extern bool autoplay;
extern uint32_t cmd_in_flight_gen;
extern bool autoplay_done;
void try_autoplay(void);
void step(void);
const char *ams_cmd_name(uint8_t c);
void gatt_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size);

// bt_order.c
extern car_order_t order;
extern radio_wait_t radio_wait;
extern bool order_cmd_waiting;
extern uint32_t order_cmd_gen;
uint32_t order_pos(uint32_t now);
void order_apply(const co_out_t *o);
void order_apply_reset(void);
void radio_media_cmd(uint8_t cmd);
void order_tick(void);

// bt_vr.c
extern bool vr_sending;
extern bool vr_a2dp_pending;
extern bool vol_cmds_ok;
void vr_feed(vr_event_t ev, int32_t value);
void vr_try_start(void);

// bt_nus.c
extern bool nus_req_pending;
extern uint32_t nus_sent;
void nus_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size);
void nus_can_send(void *ctx);

#endif
