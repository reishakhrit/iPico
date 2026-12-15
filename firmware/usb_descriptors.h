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
#define IPOD_HID_REPORT_DESC_HS_LEN 208
extern const uint8_t ipod_hid_report_desc_hs[IPOD_HID_REPORT_DESC_HS_LEN];

// HID descriptor (type 0x21, 9 bytes) from configuration 2, for GET_DESCRIPTOR(HID).
const uint8_t *ipod_hid_class_desc(void);

const uint8_t *ipod_desc_device(void);
const uint8_t *ipod_desc_config(uint8_t index);
const char *ipod_desc_string(uint8_t index);  // NULL - no string
const uint8_t *ipod_desc_device_combo(void);
const uint8_t *ipod_desc_config_combo(const uint8_t *extra, uint16_t extra_len, bool pl_first);

// Change of descriptors from console; takes effect after USB reconnect.
void usbdesc_set_ids(uint16_t pid, uint16_t bcd);
void usbdesc_set_vid(uint16_t vid, uint16_t bcdusb);
uint16_t usbdesc_get_vid(void);
uint16_t usbdesc_get_bcdusb(void);
bool usbdesc_set_string(uint8_t index, const char *text);  // "" for STR_SERIAL - no number
void usbdesc_print(void);
void usbdesc_set_serial(const char *text);  // "" - no serial number; line depends on profile
uint8_t usbdesc_serial_index(void);
// Descriptor profile: false — as ipod-gadget (default), true — as a real iPod nano 4G
// on Full Speed (PID 1263, bcdDevice 0001, serial in string 3, configuration 1 — Mass Storage, bcdHID 1.01).
void usbdesc_set_profile(bool nano);
bool usbdesc_get_profile_nano(void);
// One configuration “iPod USB Interface” (bConfigurationValue 1) instead of two.
void usbdesc_set_only_ipod(bool on);
bool usbdesc_get_only_ipod(void);
uint16_t usbdesc_get_pid(void);
uint16_t usbdesc_get_bcd(void);
void usbdesc_set_hid_hs(bool hs);  // HID report descriptor variant: false — FS (96 bytes), true — “HS” (208 bytes)
bool usbdesc_get_hid_hs(void);
const uint8_t *usbdesc_hid_report(uint16_t *len);

#endif
