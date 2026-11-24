// iPod over USB mode: HID iAP + UAC1 (descriptors — usb_descriptors.c). TinyUSB callbacks — in usbmode.c.
#ifndef IPOD_USB_H
#define IPOD_USB_H

#include <stdbool.h>
#include <stdint.h>

#include "device/usbd_pvt.h"
#include "iap.h"

extern const usbd_class_driver_t ipod_driver;
bool ipod_vendor_xfer(uint8_t rhport, uint8_t stage, const tusb_control_request_t *r);

void ipod_usb_init(bool respond, bool poke);
void ipod_usb_task(void);  // sending the report queue to 0x83
void ipod_usb_poke(void);
void ipod_usb_stats(uint32_t *rx_reports, uint32_t *tx_reports, uint32_t *tx_dropped);

void ipod_usb_set_respond(bool on);
bool ipod_usb_get_respond(void);
void ipod_usb_set_hid_hs(bool hs);  // HID descriptor and report slicing: FS or “HS”
void ipod_usb_set_poke(bool on);
bool ipod_usb_get_poke(void);
void ipod_usb_send_identify(void);
bool ipod_usb_send_payload(const uint8_t *payload, uint16_t len);  // lingo, cmd, ... → packet 0x55
iap_ctx_t *ipod_usb_iap(void);
void ipod_usb_set_hid_itf(uint8_t itf);  // HID interface number (combo: 2 or 3)
void ipod_usb_send_report(const uint8_t *report, uint16_t len);    // raw HID report (with report ID)

#endif
