#ifndef USB_DESCRIPTORS_H
#define USB_DESCRIPTORS_H

#include <stdbool.h>
#include <stdint.h>

enum {
    STR_LANGID = 0,
    STR_MANUFACTURER = 1,
    STR_PRODUCT = 2,
    STR_CFG_IPOD = 3,
    STR_CFG_PTP = 4,
    STR_SERIAL = 5,
    STR_COUNT = 6,
};

#define IPOD_EP_AUDIO_IN 0x81
#define IPOD_EP_HID_IN 0x83
#define IPOD_HID_REPORT_DESC_LEN 96

extern const uint8_t ipod_hid_report_desc[IPOD_HID_REPORT_DESC_LEN];

// HID descriptor (type 0x21, 9 bytes) from configuration 2, for GET_DESCRIPTOR(HID).
const uint8_t *ipod_hid_class_desc(void);

// Change of descriptors from console; takes effect after USB reconnect.
void usbdesc_set_ids(uint16_t pid, uint16_t bcd);
bool usbdesc_set_string(uint8_t index, const char *text);  // "" for STR_SERIAL - no number
void usbdesc_print(void);

#endif
