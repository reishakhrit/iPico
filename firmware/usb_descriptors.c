// USB descriptors "iPod" for probe
// Values are taken from ipod-gadget (gadget/ipod.h, gadget/ipod_gadget.c) and from a dump of a real
// Apple doc/ipod-usb-interface-real.txt (Andrew Onyshchuk, MIT):
// https://github.com/oandrew/ipod-gadget
// Field description: docs/iap-interface.md, sections 1–5.
#include <string.h>

#include "log.h"
#include "tusb.h"
#include "usb_descriptors.h"

static bool profile_nano;  // “nano” profile (see usbdesc_set_profile)
static bool only_ipod;     // one configuration: “iPod USB Interface” with number 1

// ---------------------------------------------------------------- Device

static tusb_desc_device_t device_desc = {  // changes from console (pid, bcd, serial)
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0x00,
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0x05AC,   // Apple
    .idProduct = 0x1297,  // iPhone 4 (default in ipod-gadget)
    .bcdDevice = 0x0310,
    .iManufacturer = STR_MANUFACTURER,
    .iProduct = STR_PRODUCT,
    .iSerialNumber = 0x00,  // as in ipod-gadget: there is no serial number
    .bNumConfigurations = 2,
};

const uint8_t *ipod_desc_device(void) {
    return (const uint8_t *)&device_desc;
}

// ---------------------------------------------------------------- HID reports (Full Speed)

const uint8_t ipod_hid_report_desc[IPOD_HID_REPORT_DESC_LEN] = {
    0x06, 0x00, 0xff, 0x09, 0x01, 0xa1, 0x01, 0x75, 0x08, 0x26, 0x80, 0x00,
    0x15, 0x00, 0x09, 0x01, 0x85, 0x01, 0x95, 0x0c, 0x82, 0x02, 0x01, 0x09,
    0x01, 0x85, 0x02, 0x95, 0x0e, 0x82, 0x02, 0x01, 0x09, 0x01, 0x85, 0x03,
    0x95, 0x14, 0x82, 0x02, 0x01, 0x09, 0x01, 0x85, 0x04, 0x95, 0x3f, 0x82,
    0x02, 0x01, 0x09, 0x01, 0x85, 0x05, 0x95, 0x08, 0x92, 0x02, 0x01, 0x09,
    0x01, 0x85, 0x06, 0x95, 0x0a, 0x92, 0x02, 0x01, 0x09, 0x01, 0x85, 0x07,
    0x95, 0x0e, 0x92, 0x02, 0x01, 0x09, 0x01, 0x85, 0x08, 0x95, 0x14, 0x92,
    0x02, 0x01, 0x09, 0x01, 0x85, 0x09, 0x95, 0x3f, 0x92, 0x02, 0x01, 0xc0,
};


// Variant “for High Speed” (commented out in ipod-gadget; matches doc/hid_descriptor.bin —
// device dump). Input reports 0x01–0x0C, output 0x0D–0x15.
const uint8_t ipod_hid_report_desc_hs[IPOD_HID_REPORT_DESC_HS_LEN] = {
    0x06, 0x00, 0xff, 0x09, 0x01, 0xa1, 0x01, 0x75, 0x08, 0x26, 0x80, 0x00,
    0x15, 0x00, 0x09, 0x01, 0x85, 0x01, 0x95, 0x05, 0x82, 0x02, 0x01, 0x09,
    0x01, 0x85, 0x02, 0x95, 0x09, 0x82, 0x02, 0x01, 0x09, 0x01, 0x85, 0x03,
    0x95, 0x0d, 0x82, 0x02, 0x01, 0x09, 0x01, 0x85, 0x04, 0x95, 0x11, 0x82,
    0x02, 0x01, 0x09, 0x01, 0x85, 0x05, 0x95, 0x19, 0x82, 0x02, 0x01, 0x09,
    0x01, 0x85, 0x06, 0x95, 0x31, 0x82, 0x02, 0x01, 0x09, 0x01, 0x85, 0x07,
    0x95, 0x5f, 0x82, 0x02, 0x01, 0x09, 0x01, 0x85, 0x08, 0x95, 0xc1, 0x82,
    0x02, 0x01, 0x09, 0x01, 0x85, 0x09, 0x96, 0x01, 0x01, 0x82, 0x02, 0x01,
    0x09, 0x01, 0x85, 0x0a, 0x96, 0x81, 0x01, 0x82, 0x02, 0x01, 0x09, 0x01,
    0x85, 0x0b, 0x96, 0x01, 0x02, 0x82, 0x02, 0x01, 0x09, 0x01, 0x85, 0x0c,
    0x96, 0xff, 0x02, 0x82, 0x02, 0x01, 0x09, 0x01, 0x85, 0x0d, 0x95, 0x05,
    0x92, 0x02, 0x01, 0x09, 0x01, 0x85, 0x0e, 0x95, 0x09, 0x92, 0x02, 0x01,
    0x09, 0x01, 0x85, 0x0f, 0x95, 0x0d, 0x92, 0x02, 0x01, 0x09, 0x01, 0x85,
    0x10, 0x95, 0x11, 0x92, 0x02, 0x01, 0x09, 0x01, 0x85, 0x11, 0x95, 0x19,
    0x92, 0x02, 0x01, 0x09, 0x01, 0x85, 0x12, 0x95, 0x31, 0x92, 0x02, 0x01,
    0x09, 0x01, 0x85, 0x13, 0x95, 0x5f, 0x92, 0x02, 0x01, 0x09, 0x01, 0x85,
    0x14, 0x95, 0xc1, 0x92, 0x02, 0x01, 0x09, 0x01, 0x85, 0x15, 0x95, 0xff,
    0x92, 0x02, 0x01, 0xc0,
};

// ---------------------------------------------------------------- Configuration 1: stub “PTP”

#define CFG1_LEN (9 + 9)
static const uint8_t cfg1_desc[CFG1_LEN] = {
    // configuration: 1 interface, number 1, string “PTP”, own power, 500 milliamps
    9, TUSB_DESC_CONFIGURATION, U16_TO_U8S_LE(CFG1_LEN), 1, 1, STR_CFG_PTP, 0xC0, 250,
    // interface 0: Imaging / Still Image / PTP, without endpoints
    9, TUSB_DESC_INTERFACE, 0, 0, 0, 0x06, 0x01, 0x01, 0,
};

// nano profile: configuration 1 as in a real iPod nano 4G at Full Speed (lsusb -v,
// https://pastebin.com/Frr3hjgr): Mass Storage 08/06/50, bulk 0x83 IN and 0x02 OUT of 64 bytes each, no string.
#define CFG1_NANO_LEN (9 + 9 + 7 + 7)
static const uint8_t cfg1_nano_desc[CFG1_NANO_LEN] = {
    9, TUSB_DESC_CONFIGURATION, U16_TO_U8S_LE(CFG1_NANO_LEN), 1, 1, 0, 0xC0, 250,
    9, TUSB_DESC_INTERFACE, 0, 0, 2, 0x08, 0x06, 0x50, 0,
    7, TUSB_DESC_ENDPOINT, 0x83, 0x02, U16_TO_U8S_LE(64), 0,
    7, TUSB_DESC_ENDPOINT, 0x02, 0x02, U16_TO_U8S_LE(64), 0,
};

// ---------------------------------------------------------------- Configuration 2: “iPod USB Interface”

#define CFG2_LEN (9 + 9 + 9 + 12 + 9 + 9 + 9 + 7 + 35 + 9 + 7 + 9 + 9 + 7)
static uint8_t cfg2_desc[CFG2_LEN] = {  // The length of the HID- reports is changed by the hid command
    // configuration: 3 interfaces, number 2, own power, 500 milliamps
    9, TUSB_DESC_CONFIGURATION, U16_TO_U8S_LE(CFG2_LEN), 3, 2, STR_CFG_IPOD, 0xC0, 250,

    // interface 0: Audio Control
    9, TUSB_DESC_INTERFACE, 0, 0, 0, 0x01, 0x01, 0x00, 0,
    // UAC 1.00 header, total length 30, one collection: interface 1
    9, 0x24, 0x01, U16_TO_U8S_LE(0x0100), U16_TO_U8S_LE(30), 1, 1,
    // input terminal 1: type 0x0201, linked to 2, 2 channels (L, R)
    12, 0x24, 0x02, 1, U16_TO_U8S_LE(0x0201), 2, 2, U16_TO_U8S_LE(0x0003), 0, 0,
    // output terminal 2: USB Streaming 0x0101, linked to 1, source 1
    9, 0x24, 0x03, 2, U16_TO_U8S_LE(0x0101), 1, 1, 0,

    // interface 1, alt 0: Audio Streaming without endpoints
    9, TUSB_DESC_INTERFACE, 1, 0, 0, 0x01, 0x02, 0x00, 0,
    // interface 1, alt 1: Audio Streaming, one endpoint
    9, TUSB_DESC_INTERFACE, 1, 1, 1, 0x01, 0x02, 0x00, 0,
    // AS general: 2 terminal, 1 delay, PCM
    7, 0x24, 0x01, 2, 1, U16_TO_U8S_LE(0x0001),
    // Type I format: 2 channels, 2 bytes, 16 bits, 9 frequencies 8000…48000 Hz
    35, 0x24, 0x02, 1, 2, 2, 16, 9,
    0x40, 0x1F, 0x00, 0x11, 0x2B, 0x00, 0xE0, 0x2E, 0x00, 0x80, 0x3E, 0x00, 0x22, 0x56, 0x00,
    0xC0, 0x5D, 0x00, 0x00, 0x7D, 0x00, 0x44, 0xAC, 0x00, 0x80, 0xBB, 0x00,
    // 0x81 IN endpoint, isochronous, no synchronization, 192 bytes, interval 1 (Full Speed)
    9, TUSB_DESC_ENDPOINT, IPOD_EP_AUDIO_IN, 0x01, U16_TO_U8S_LE(192), 1, 0, 0,
    // Audio endpoint: frequency control
    7, 0x25, 0x01, 0x01, 0, U16_TO_U8S_LE(0),

    // interface 2: HID without subclass, one endpoint
    9, TUSB_DESC_INTERFACE, 2, 0, 1, 0x03, 0x00, 0x00, 0,
    // HID 1.11, one report descriptor
    9, 0x21, U16_TO_U8S_LE(0x0111), 0, 1, 0x22, U16_TO_U8S_LE(IPOD_HID_REPORT_DESC_LEN),
    // 0x83 IN endpoint, interrupts, 64 bytes, interval 1
    7, TUSB_DESC_ENDPOINT, IPOD_EP_HID_IN, 0x03, U16_TO_U8S_LE(64), 1,
};

_Static_assert(CFG2_LEN == 149, "The length of configuration 2 must match the real device (149).");
_Static_assert(sizeof(ipod_hid_report_desc) == 96, "ipod-gadget report descriptor — 96 bytes");

const uint8_t *ipod_hid_class_desc(void) {
    return cfg2_desc + CFG2_LEN - 7 - 9;  // HID- descriptor before the last point
}

const uint8_t *ipod_desc_config(uint8_t index) {
    if (only_ipod) return index == 0 ? cfg2_desc : NULL;
    if (index == 0) return profile_nano ? cfg1_nano_desc : cfg1_desc;
    if (index == 1) return cfg2_desc;
    return NULL;
}

// ---------------------------------------------------------------- Strings

#define STR_MAX 48
static char strings[STR_COUNT][STR_MAX + 1] = {
    [STR_MANUFACTURER] = "Apple Inc.",
    [STR_PRODUCT] = "iPod",
    [STR_CFG_IPOD] = "iPod USB Interface",
    [STR_CFG_PTP] = "PTP",
    [STR_SERIAL] = "",  // empty — no serial number (iSerialNumber = 0)
};

const char *ipod_desc_string(uint8_t index) {
    if (index == 0 || index >= STR_COUNT || strings[index][0] == 0) return NULL;
    return strings[index];
}

// ---------------------------------------------------------------- changes from the console

static bool hid_hs;
static uint8_t serial_idx = STR_SERIAL;  // gadget: string 5; nano: string 3, as in real iPod

void usbdesc_set_ids(uint16_t pid, uint16_t bcd) {
    device_desc.idProduct = pid;
    device_desc.bcdDevice = bcd;
}

void usbdesc_set_vid(uint16_t vid, uint16_t bcdusb) {
    device_desc.idVendor = vid;
    device_desc.bcdUSB = bcdusb;
}

uint16_t usbdesc_get_vid(void) { return device_desc.idVendor; }
uint16_t usbdesc_get_bcdusb(void) { return device_desc.bcdUSB; }

bool usbdesc_set_string(uint8_t index, const char *text) {
    if (index == 0 || index >= STR_COUNT) return false;
    strncpy(strings[index], text, STR_MAX);
    strings[index][STR_MAX] = 0;
    if (index == serial_idx) device_desc.iSerialNumber = strings[serial_idx][0] ? serial_idx : 0;
    return true;
}

void usbdesc_set_serial(const char *text) { usbdesc_set_string(serial_idx, text); }

uint8_t usbdesc_serial_index(void) { return serial_idx; }

// HID descriptor (0x21) inside configuration 2 and its string number.
static uint8_t *cfg2_hid(void) { return cfg2_desc + CFG2_LEN - 7 - 9; }

void usbdesc_set_profile(bool nano) {
    profile_nano = nano;
    for (uint8_t i = 1; i < STR_COUNT; i++) strings[i][0] = 0;
    usbdesc_set_string(STR_MANUFACTURER, "Apple Inc.");
    usbdesc_set_string(STR_PRODUCT, "iPod");
    uint8_t *hid = cfg2_hid();
    if (nano) {
        // as iPod nano 4G at Full Speed: bcdDevice 0001, serial string 3 (16 hex, conditional),
        // configuration 2 — string 4, bcdHID 1.01
        serial_idx = 3;
        usbdesc_set_string(4, "iPod USB Interface");
        usbdesc_set_string(3, "000A270000C0FFEE");
        device_desc.idProduct = 0x1263;
        device_desc.bcdDevice = 0x0001;
        cfg2_desc[6] = 4;
        hid[2] = 0x01;
        hid[3] = 0x01;
    } else {
        // as ipod-gadget
        serial_idx = STR_SERIAL;
        usbdesc_set_string(STR_CFG_IPOD, "iPod USB Interface");
        usbdesc_set_string(STR_CFG_PTP, "PTP");
        device_desc.iSerialNumber = 0;
        device_desc.idProduct = 0x1297;
        device_desc.bcdDevice = 0x0310;
        cfg2_desc[6] = STR_CFG_IPOD;
        hid[2] = 0x11;
        hid[3] = 0x01;
    }
}

bool usbdesc_get_profile_nano(void) { return profile_nano; }

void usbdesc_set_only_ipod(bool on) {
    only_ipod = on;
    device_desc.bNumConfigurations = on ? 1 : 2;
    cfg2_desc[5] = on ? 1 : 2;  // bConfigurationValue
}

bool usbdesc_get_only_ipod(void) { return only_ipod; }

uint16_t usbdesc_get_pid(void) { return device_desc.idProduct; }
uint16_t usbdesc_get_bcd(void) { return device_desc.bcdDevice; }

void usbdesc_print(void) {
    uint8_t *hid = cfg2_hid();
    log_line("DESC profile=%s only_ipod=%d VID %04X PID %04X bcdDevice %04X iSerialNumber=%u cfg2_str=%u bcdHID=%02X%02X hid=%s",
             profile_nano ? "nano" : "gadget", only_ipod, device_desc.idVendor, device_desc.idProduct, device_desc.bcdDevice,
             device_desc.iSerialNumber, cfg2_desc[6], hid[3], hid[2], hid_hs ? "hs" : "fs");
    for (uint8_t i = 1; i < STR_COUNT; i++) log_line("DESC str[%u] = \"%s\"", i, strings[i]);
}

void usbdesc_set_hid_hs(bool hs) {
    hid_hs = hs;
    uint16_t len = hs ? IPOD_HID_REPORT_DESC_HS_LEN : IPOD_HID_REPORT_DESC_LEN;
    uint8_t *hid = cfg2_hid();
    hid[7] = (uint8_t)len;
    hid[8] = (uint8_t)(len >> 8);
}

bool usbdesc_get_hid_hs(void) { return hid_hs; }

const uint8_t *usbdesc_hid_report(uint16_t *len) {
    *len = hid_hs ? IPOD_HID_REPORT_DESC_HS_LEN : IPOD_HID_REPORT_DESC_LEN;
    return hid_hs ? ipod_hid_report_desc_hs : ipod_hid_report_desc;
}

// ---------------------------------------------------------------- Combo mode

// Composite device: “iPod USB Interface” interfaces (0–2) + PL2303 vendor interface (3)
// in a single configuration. The device descriptor is like the iPod's, but with one configuration.
const uint8_t *ipod_desc_device_combo(void) {
    static tusb_desc_device_t d;
    d = device_desc;
    d.bNumConfigurations = 1;
    return (const uint8_t *)&d;
}

// pl_first: PL2303 vendor interface comes first (number 0), iPod interfaces are shifted by 1.
const uint8_t *ipod_desc_config_combo(const uint8_t *extra, uint16_t extra_len, bool pl_first) {
    static uint8_t buf[CFG2_LEN + 64];
    if (extra_len > sizeof(buf) - CFG2_LEN) extra_len = 0;
    uint16_t total = (uint16_t)(CFG2_LEN + extra_len);
    memcpy(buf, cfg2_desc, 9);  // configuration header
    uint16_t off = 9;
    if (pl_first) {
        memcpy(buf + off, extra, extra_len);
        off = (uint16_t)(off + extra_len);
    }
    uint16_t ipod_start = off;
    memcpy(buf + off, cfg2_desc + 9, CFG2_LEN - 9);
    off = (uint16_t)(off + CFG2_LEN - 9);
    if (!pl_first) memcpy(buf + off, extra, extra_len);
    if (pl_first) {
        // shift the iPod interface numbers and the AC header link to the stream (baInterfaceNr)
        for (uint16_t i = ipod_start; i < ipod_start + CFG2_LEN - 9; i = (uint16_t)(i + buf[i])) {
            if (buf[i + 1] == TUSB_DESC_INTERFACE) buf[i + 2]++;
            else if (buf[i + 1] == 0x24 && buf[i + 2] == 0x01 && buf[i] == 9 && buf[i + 7] == 1) buf[i + 8]++;
            if (buf[i] == 0) break;
        }
    }
    buf[2] = (uint8_t)total;
    buf[3] = (uint8_t)(total >> 8);
    buf[4] = extra_len ? 4 : 3;  // bNumInterfaces
    buf[5] = 1;                  // bConfigurationValue
    return buf;
}
