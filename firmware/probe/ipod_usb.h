#ifndef IPOD_USB_H
#define IPOD_USB_H

#include <stdbool.h>
#include <stdint.h>

// respond = false — listen only; true — respond to General lingo.
void ipod_usb_init(bool respond);

// Call in the main loop after tud_task(): sending the report queue to the 0x83 endpoint.
void ipod_usb_task(void);

// Call in the main loop. With PROBE_POKE=1: after HID is connected it sends RequestIdentify
// (after 1 s, then every 3 s, up to 10 times) until no report came from the radio.
void ipod_usb_poke(void);

// Counters for the periodic “alive” line.
void ipod_usb_stats(uint32_t *rx_reports, uint32_t *tx_reports, uint32_t *tx_dropped);

// Console commands.
void ipod_usb_set_respond(bool on);
void ipod_usb_set_hid_hs(bool hs);  // HID descriptor and report slicing: FS or “HS”
bool ipod_usb_get_respond(void);
void ipod_usb_set_poke(bool on);
bool ipod_usb_get_poke(void);
void ipod_usb_send_identify(void);
bool ipod_usb_send_payload(const uint8_t *payload, uint16_t len);  // lingo, cmd, ... → packet 0x55
void ipod_usb_send_report(const uint8_t *report, uint16_t len);    // raw HID report (with report ID)
void ipod_usb_reconnect(uint32_t off_ms);
void ipod_usb_set_lines(uint8_t state);
void ipod_usb_set_delay(uint32_t ms);
void ipod_usb_set_ack13(uint8_t status);                 // ACK status on 0x13; FF — no ACK
void ipod_usb_set_extra13(const uint8_t *p, uint8_t n);  // packet after the reply to 0x13 (n=0 — none) // PL2303 mode: radio response delay // PL2303 mode: line state DCD/DSR/RI/CTS to the 0x81 endpoint // disconnect and reconnect

#endif
