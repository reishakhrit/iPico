// USB descriptors of the PL2303 bridge.
#include "pl2303_internal.h"

#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------- Descriptors

tusb_desc_device_t device_desc = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0110,  // As in Yatour CBT300-BMW (USB 1.1).
    .bDeviceClass = 0x00,
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0x067B,   // Prolific
    .idProduct = 0x2303,  // PL2303
    .bcdDevice = 0x0300,  // like Yatour (PL2303HX)
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 0,
    .bNumConfigurations = 1,
};

#define CFG_LEN (9 + 9 + 7 + 7 + 7)
static const uint8_t cfg_desc[CFG_LEN] = {
    // one configuration, bus power, 100 milliamps (typical for PL2303)
    9, TUSB_DESC_CONFIGURATION, U16_TO_U8S_LE(CFG_LEN), 1, 1, 0, 0x80, 50,
    // interface 0: vendor specific, 3 endpoints
    9, TUSB_DESC_INTERFACE, 0, 0, 3, 0xFF, 0x00, 0x00, 0,
    7, TUSB_DESC_ENDPOINT, EP_INT_IN, 0x03, U16_TO_U8S_LE(10), 1,
    7, TUSB_DESC_ENDPOINT, EP_BULK_OUT, 0x02, U16_TO_U8S_LE(BULK_SIZE), 0,
    7, TUSB_DESC_ENDPOINT, EP_BULK_IN, 0x02, U16_TO_U8S_LE(BULK_SIZE), 0,
};
char strings[4][STR_MAX + 1] = {
    [1] = "Prolific Technology Inc.",
    [2] = "USB-Serial Controller",
    [3] = "",
};

const uint8_t *pl_desc_device(void) { return (const uint8_t *)&device_desc; }

const uint8_t *pl_desc_config(uint8_t index) { return index == 0 ? cfg_desc : NULL; }

// PL2303 vendor interface block for a composite device (combo mode): interface number itf,
// endpoints 0x84 (interrupts), 0x05 (bulk OUT), 0x86 (bulk IN) — do not overlap with the iPod endpoints.
const uint8_t *pl_combo_itf(uint8_t itf, uint16_t *len) {
    static uint8_t blk[9 + 7 + 7 + 7];
    const uint8_t b[] = {
        9, TUSB_DESC_INTERFACE, itf, 0, 3, 0xFF, 0x00, 0x00, 0,
        7, TUSB_DESC_ENDPOINT, 0x84, 0x03, U16_TO_U8S_LE(10), 1,
        7, TUSB_DESC_ENDPOINT, 0x05, 0x02, U16_TO_U8S_LE(BULK_SIZE), 0,
        7, TUSB_DESC_ENDPOINT, 0x86, 0x02, U16_TO_U8S_LE(BULK_SIZE), 0,
    };
    memcpy(blk, b, sizeof(b));
    *len = sizeof(blk);
    return blk;
}

const char *pl_desc_string(uint8_t index) {
    if (index < 1 || index > 3 || strings[index][0] == 0) return NULL;
    return strings[index];
}

void pl_set_ids(uint16_t vid, uint16_t pid, uint16_t bcd, uint16_t bcdusb) {
    device_desc.idVendor = vid;
    device_desc.idProduct = pid;
    device_desc.bcdDevice = bcd;
    device_desc.bcdUSB = bcdusb;
}

void pl_get_ids(uint16_t *vid, uint16_t *pid, uint16_t *bcd, uint16_t *bcdusb) {
    *vid = device_desc.idVendor;
    *pid = device_desc.idProduct;
    *bcd = device_desc.bcdDevice;
    *bcdusb = device_desc.bcdUSB;
}

bool pl_set_string(uint8_t index, const char *text) {
    if (index < 1 || index > 3) return false;
    snprintf(strings[index], sizeof(strings[index]), "%s", text);
    if (index == 3) device_desc.iSerialNumber = strings[3][0] ? 3 : 0;
    return true;
}
