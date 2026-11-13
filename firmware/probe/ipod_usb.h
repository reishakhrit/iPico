#ifndef IPOD_USB_H
#define IPOD_USB_H

#include <stdbool.h>
#include <stdint.h>

// respond = false — listen only; true — respond to General lingo.
void ipod_usb_init(bool respond);

// Call in the main loop after tud_task(): sending the report queue to the 0x83 endpoint.
void ipod_usb_task(void);

// Counters for the periodic “alive” line.
void ipod_usb_stats(uint32_t *rx_reports, uint32_t *tx_reports, uint32_t *tx_dropped);

#endif
