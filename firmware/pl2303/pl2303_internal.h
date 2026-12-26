// Shared inside firmware/pl2303/ only: the state and the functions that more than one pl2303*.c file uses.
// Everything else stays static in its own file; the public API is pl2303.h.
#ifndef PL2303_INTERNAL_H
#define PL2303_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "iap.h"
#include "pl2303.h"
#include "tusb.h"

#define EP_INT_IN 0x81
#define EP_BULK_OUT 0x02
#define EP_BULK_IN 0x83
#define BULK_SIZE 64
#define STR_MAX 48

// pl2303.c
extern iap_ctx_t iap;
extern bool tx_busy;
extern uint32_t txf_head, txf_tail;
extern uint32_t rx_bytes, tx_bytes, tx_dropped;
extern uint32_t reply_delay_us;
extern bool bootsel_request;

// pl2303_desc.c
extern tusb_desc_device_t device_desc;
extern char strings[4][STR_MAX + 1];

// pl2303_usb.c
extern uint8_t ep_int, ep_out, ep_in;
extern bool eps_open;
extern uint8_t line_state;
bool send_line_state(void);

#endif
