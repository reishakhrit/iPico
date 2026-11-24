// Mode "Y-cable BMW": bridge PL2303 + serial iAP (see pl2303.c).
#ifndef PL2303_H
#define PL2303_H

#include <stdbool.h>
#include <stdint.h>

#include "device/usbd_pvt.h"
#include "iap.h"

extern const usbd_class_driver_t pl_driver;

const uint8_t *pl_desc_device(void);
const uint8_t *pl_desc_config(uint8_t index);
const char *pl_desc_string(uint8_t index);  // NULL - no string
const uint8_t *pl_combo_itf(uint8_t itf, uint16_t *len);  // vendor interface for combo mode
bool pl_vendor_xfer(uint8_t rhport, uint8_t stage, const tusb_control_request_t *r);

void pl_init(bool respond, bool poke);
void pl_task(void);
void pl_poke(void);
void pl_stats(uint32_t *rx, uint32_t *tx, uint32_t *drop);

void pl_set_ids(uint16_t vid, uint16_t pid, uint16_t bcd, uint16_t bcdusb);
void pl_get_ids(uint16_t *vid, uint16_t *pid, uint16_t *bcd, uint16_t *bcdusb);
bool pl_set_string(uint8_t index, const char *text);  // 1 manufacturer, 2 product, 3 serial ("" — none)

void pl_set_respond(bool on);
bool pl_get_respond(void);
void pl_set_poke(bool on);
bool pl_get_poke(void);
void pl_send_identify(void);
bool pl_send_payload(const uint8_t *payload, uint16_t len);
void pl_send_raw(const uint8_t *data, uint16_t len);
void pl_set_lines(uint8_t state);
uint8_t pl_get_lines(void);
void pl_set_delay(uint32_t ms);
uint32_t pl_get_delay(void);
bool pl_set_vreg(uint16_t wvalue, uint8_t value);
void pl_clear_vregs(void);
void pl_print(void);
iap_ctx_t *pl_iap(void);

#endif
