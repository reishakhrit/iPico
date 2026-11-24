// USB mode manager: one firmware — two “personalities” (iPod over USB or PL2303 Y-cable).
// All TinyUSB callbacks are here; the mode is changed by the mode command and takes effect after reconnect.
#ifndef USBMODE_H
#define USBMODE_H

#include <stdbool.h>
#include <stdint.h>

#include "iap.h"

typedef enum { USBMODE_IPOD = 0, USBMODE_PL2303 = 1, USBMODE_COMBO = 2 } usbmode_t;

void usbmode_set(usbmode_t m);
usbmode_t usbmode_get(void);
const char *usbmode_name(void);

void usbmode_set_combo_pl_first(bool on);  // combo: PL2303 interface first (number 0)
bool usbmode_get_combo_pl_first(void);
void usbmode_reconnect(uint32_t off_ms);  // disconnect from the bus and reconnect
void usbmode_task(void);                  // in the main loop: reconnection, sending, rules

// Activity in the current mode (for console and rules).
bool usbmode_send_payload(const uint8_t *payload, uint16_t len);
void usbmode_send_identify(void);
void usbmode_set_respond(bool on);
bool usbmode_get_respond(void);
void usbmode_set_poke(bool on);
bool usbmode_get_poke(void);
iap_ctx_t *usbmode_iap(void);  // iAP context of the current mode (pl2303/combo - sequential)
void usbmode_stats(uint32_t *rx, uint32_t *tx, uint32_t *drop);

#endif
