// "Y-cable BMW" mode: Pico appears as a USB bridge → serial port Prolific PL2303
// (as reported by the regular Y-cable BMW/MINI and as the Yatour CBT300-BMW adapter, see
// docs/yatour-cbt300.md), and by "serial port" speaks like iPod over iAP (FF 55 …).
// Bytes from the radio arrive at bulk OUT 0x02, answers go to bulk IN 0x83, endpoint 0x81 — line states.
//
// The file replaces usb_descriptors.c and ipod_usb.c in the probe_pl2303 target and implements their functions,
// so that console (console.c) and main.c work unchanged.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "device/usbd_pvt.h"
#include "iap.h"
#include "ipod_usb.h"
#include "log.h"
#include "pico/time.h"
#include "tusb.h"
#include "usb_descriptors.h"

#define EP_INT_IN 0x81
#define EP_BULK_OUT 0x02
#define EP_BULK_IN 0x83
#define BULK_SIZE 64

// ---------------------------------------------------------------- Descriptors

static tusb_desc_device_t device_desc = {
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

#define STR_MAX 48
static char strings[4][STR_MAX + 1] = {
    [1] = "Prolific Technology Inc.",
    [2] = "USB-Serial Controller",
    [3] = "",
};

const uint8_t *tud_descriptor_device_cb(void) {
    log_line("USB GET_DESCRIPTOR device");
    return (const uint8_t *)&device_desc;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    log_line("USB GET_DESCRIPTOR configuration index=%u", index);
    return index == 0 ? cfg_desc : NULL;
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    static uint16_t out[1 + STR_MAX];
    log_line("USB GET_DESCRIPTOR string index=%u lang=%04X", index, langid);
    uint8_t n;
    if (index == 0) {
        out[1] = 0x0409;
        n = 1;
    } else {
        if (index > 3 || strings[index][0] == 0) return NULL;
        n = (uint8_t)strlen(strings[index]);
        for (uint8_t i = 0; i < n; i++) out[1 + i] = (uint16_t)strings[index][i];
    }
    out[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * n + 2));
    return out;
}

// usb_descriptors.h functions for console
void usbdesc_set_ids(uint16_t pid, uint16_t bcd) {
    device_desc.idProduct = pid;
    device_desc.bcdDevice = bcd;
}
uint16_t usbdesc_get_pid(void) { return device_desc.idProduct; }
uint16_t usbdesc_get_bcd(void) { return device_desc.bcdDevice; }
bool usbdesc_set_string(uint8_t index, const char *text) {
    if (index == 0 || index > 3) return false;
    strncpy(strings[index], text, STR_MAX);
    strings[index][STR_MAX] = 0;
    if (index == 3) device_desc.iSerialNumber = strings[3][0] ? 3 : 0;
    return true;
}
void usbdesc_set_serial(const char *text) { usbdesc_set_string(3, text); }
uint8_t usbdesc_serial_index(void) { return 3; }
void usbdesc_set_profile(bool nano) { (void)nano; log_line("CMD note: profile is not used in PL2303 mode"); }
bool usbdesc_get_profile_nano(void) { return false; }
void usbdesc_set_only_ipod(bool on) { (void)on; log_line("CMD note: onlyipod in PL2303 mode is not used"); }
bool usbdesc_get_only_ipod(void) { return false; }
void usbdesc_set_hid_hs(bool hs) { (void)hs; }
void usbdesc_print(void) {
    log_line("DESC mode=PL2303 VID %04X PID %04X bcdDevice %04X bcdUSB %04X iSerialNumber=%u", device_desc.idVendor,
             device_desc.idProduct, device_desc.bcdDevice, device_desc.bcdUSB, device_desc.iSerialNumber);
    for (uint8_t i = 1; i <= 3; i++) log_line("DESC str[%u] = \"%s\"", i, strings[i]);
}

// ---------------------------------------------------------------- State

static iap_ctx_t iap;
static bool eps_open;
static CFG_TUSB_MEM_ALIGN uint8_t rx_buf[BULK_SIZE];
static CFG_TUSB_MEM_ALIGN uint8_t tx_buf[BULK_SIZE];
static CFG_TUSB_MEM_ALIGN uint8_t ctl_buf[64];
static uint8_t line_coding[7] = {0x80, 0x25, 0x00, 0x00, 0x00, 0x00, 0x08};  // 9600 8N1
static bool tx_busy;
static CFG_TUSB_MEM_ALIGN uint8_t int_buf[10];
static bool send_line_state(void);
static uint8_t line_state;  // DCD 0x01, DSR 0x02, RI 0x08, CTS 0x80 (as in the pl2303 driver)

#define TXF_SIZE 4096  // power of two
static uint8_t txf[TXF_SIZE];
static uint32_t txf_head, txf_tail;

static uint32_t rx_bytes, tx_bytes, tx_dropped;

// Response delay: a real iPod at 19200 baud cannot answer before the car's packet reaches it.
// over the wire (~10 ms per 19 bytes) and it will process it. Changed by the command delay <ms>.
static uint32_t reply_delay_us = 30000;
static uint64_t tx_not_before;

static void serial_send(const uint8_t *data, uint16_t len) {
    log_trace('}', data, len);  // "}" — bytes from the probe radio
    if (TXF_SIZE - (txf_head - txf_tail) < len) {
        tx_dropped += len;
        log_line("SERIAL TX FIFO FULL, %u bytes dropped", len);
        return;
    }
    if (txf_head == txf_tail) tx_not_before = time_us_64() + reply_delay_us;
    for (uint16_t i = 0; i < len; i++) txf[(txf_head + i) & (TXF_SIZE - 1)] = data[i];
    txf_head += len;
}

static void arm_rx(void) {
    if (eps_open && usbd_edpt_claim(0, EP_BULK_OUT)) {
        if (!usbd_edpt_xfer(0, EP_BULK_OUT, rx_buf, BULK_SIZE)) usbd_edpt_release(0, EP_BULK_OUT);
    }
}

void ipod_usb_task(void) {
    if (tx_busy || txf_tail == txf_head || !eps_open || !tud_ready()) return;
    if (time_us_64() < tx_not_before) return;
    uint32_t n = txf_head - txf_tail;
    if (n > BULK_SIZE) n = BULK_SIZE;
    for (uint32_t i = 0; i < n; i++) tx_buf[i] = txf[(txf_tail + i) & (TXF_SIZE - 1)];
    if (usbd_edpt_claim(0, EP_BULK_IN)) {
        if (usbd_edpt_xfer(0, EP_BULK_IN, tx_buf, (uint16_t)n)) {
            tx_busy = true;
            txf_tail += n;
            tx_bytes += n;
        } else {
            usbd_edpt_release(0, EP_BULK_IN);
        }
    }
}

// ---------------------------------------------------------------- Class driver

static void drv_init(void) {}
static bool drv_deinit(void) { return true; }

static void drv_reset(uint8_t rhport) {
    (void)rhport;
    log_line("USB bus reset / configuration cleared");
    eps_open = false;
    tx_busy = false;
    txf_head = txf_tail = 0;
    iap_reset(&iap);
}

static uint16_t drv_open(uint8_t rhport, const tusb_desc_interface_t *itf, uint16_t max_len) {
    const uint8_t *p = (const uint8_t *)itf;
    const uint8_t *end = p + max_len;
    uint16_t len = 0;
    uint8_t opened = 0;
    while (p < end && p[0] > 0) {
        if (p[1] == TUSB_DESC_INTERFACE && len > 0) break;
        if (p[1] == TUSB_DESC_ENDPOINT) {
            if (usbd_edpt_open(rhport, (const tusb_desc_endpoint_t *)p)) opened++;
            else log_line("USB ERROR: cannot open EP %02X", p[2]);
        }
        len = (uint16_t)(len + p[0]);
        p += p[0];
    }
    eps_open = opened == 3;
    log_line("USB open itf=%u class=%02X len=%u eps=%u", itf->bInterfaceNumber, itf->bInterfaceClass, len, opened);
    log_line("MARK PL2303_CONFIGURED");
    arm_rx();
    if (line_state) send_line_state();
    return len;
}

// Class requests of CDC-ACM to the interface (the PL2303 driver uses them too).
static bool drv_control_xfer_cb(uint8_t rhport, uint8_t stage, const tusb_control_request_t *r) {
    if (r->bmRequestType_bit.type != TUSB_REQ_TYPE_CLASS) {
        if (stage == CONTROL_STAGE_SETUP)
            log_line("USB itf SETUP type=%u bReq=%02X wValue=%04X wIndex=%04X wLength=%u (stall)",
                     r->bmRequestType_bit.type, r->bRequest, r->wValue, r->wIndex, r->wLength);
        return false;
    }
    switch (r->bRequest) {
        case 0x20:  // SET_LINE_CODING
            if (stage == CONTROL_STAGE_SETUP) return tud_control_xfer(rhport, r, line_coding, sizeof(line_coding));
            if (stage == CONTROL_STAGE_DATA) {
                uint32_t baud = (uint32_t)line_coding[0] | (uint32_t)line_coding[1] << 8 |
                                (uint32_t)line_coding[2] << 16 | (uint32_t)line_coding[3] << 24;
                log_line("MARK SET_LINE_CODING baud=%lu stop=%u parity=%u bits=%u", (unsigned long)baud,
                         line_coding[4], line_coding[5], line_coding[6]);
            }
            return true;
        case 0x21:  // GET_LINE_CODING
            if (stage == CONTROL_STAGE_SETUP) {
                log_line("USB GET_LINE_CODING");
                return tud_control_xfer(rhport, r, line_coding, sizeof(line_coding));
            }
            return true;
        case 0x22:  // SET_CONTROL_LINE_STATE
            if (stage == CONTROL_STAGE_SETUP) {
                log_line("MARK SET_CONTROL_LINE_STATE DTR=%u RTS=%u", r->wValue & 1, (r->wValue >> 1) & 1);
                return tud_control_status(rhport, r);
            }
            return true;
        case 0x23:  // SEND_BREAK
            if (stage == CONTROL_STAGE_SETUP) {
                log_line("USB SEND_BREAK %u", r->wValue);
                return tud_control_status(rhport, r);
            }
            return true;
        default:
            if (stage == CONTROL_STAGE_SETUP)
                log_line("USB class SETUP bReq=%02X wValue=%04X wIndex=%04X wLength=%u (stall)", r->bRequest,
                         r->wValue, r->wIndex, r->wLength);
            return false;
    }
}

static bool drv_xfer_cb(uint8_t rhport, uint8_t ep_addr, xfer_result_t result, uint32_t xferred) {
    (void)rhport;
    if (ep_addr == EP_BULK_OUT) {
        if (result == XFER_RESULT_SUCCESS && xferred) {
            rx_bytes += xferred;
            log_trace('{', rx_buf, (uint16_t)xferred);  // "{" — bytes from the radio
            iap_on_serial(&iap, rx_buf, (uint16_t)xferred);
        }
        arm_rx();
    } else if (ep_addr == EP_BULK_IN) {
        tx_busy = false;
    } else if (ep_addr == EP_INT_IN) {
        log_line("MARK LINES delivered (car took the line states) result=%d", result);
    }
    return true;
}

static const usbd_class_driver_t pl2303_driver = {
#if CFG_TUSB_DEBUG >= 2
    .name = "PL2303",
#endif
    .init = drv_init,
    .deinit = drv_deinit,
    .reset = drv_reset,
    .open = drv_open,
    .control_xfer_cb = drv_control_xfer_cb,
    .xfer_cb = drv_xfer_cb,
    .sof = NULL,
};

usbd_class_driver_t const *usbd_app_driver_get_cb(uint8_t *driver_count) {
    *driver_count = 1;
    return &pl2303_driver;
}

// PL2303 (0x40/0xC0, bRequest 0x01): read and write registers of the chip.
// Write it all down in a log: this is how the car block initializes “cable”.
bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, const tusb_control_request_t *r) {
    uint16_t n = r->wLength < sizeof(ctl_buf) ? r->wLength : sizeof(ctl_buf);
    if (stage == CONTROL_STAGE_SETUP) {
        log_line("USB vendor %s bReq=%02X wValue=%04X wIndex=%04X wLength=%u",
                 r->bmRequestType_bit.direction ? "in" : "out", r->bRequest, r->wValue, r->wIndex, r->wLength);
        if (n == 0) return tud_control_status(rhport, r);
        if (r->bmRequestType_bit.direction == TUSB_DIR_IN) memset(ctl_buf, 0, n);
        return tud_control_xfer(rhport, r, ctl_buf, n);
    }
    if (stage == CONTROL_STAGE_DATA && r->bmRequestType_bit.direction == TUSB_DIR_OUT) log_trace('v', ctl_buf, n);
    return true;
}

void tud_mount_cb(void) { log_line("USB MOUNTED (configured)"); }
void tud_umount_cb(void) { log_line("USB UNMOUNTED"); }
void tud_suspend_cb(bool remote_wakeup_en) { log_line("USB SUSPEND rwu=%d", remote_wakeup_en); }
void tud_resume_cb(void) { log_line("USB RESUME"); }

// ---------------------------------------------------------------- functions of ipod_usb.h

static void iap_log(const char *fmt, ...) {
    char line[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    log_line("%s", line);
}

void ipod_usb_init(bool respond) {
    iap_init(&iap, respond, serial_send, iap_log);
    iap.serial = true;
}

void ipod_usb_stats(uint32_t *rx, uint32_t *tx, uint32_t *drop) {
    *rx = rx_bytes;
    *tx = tx_bytes;
    *drop = tx_dropped;
}

#ifndef PROBE_POKE
#define PROBE_POKE 0
#endif
static bool poke_enabled = PROBE_POKE;
static uint64_t reconnect_at;

void ipod_usb_poke(void) {
    static bool was_ready;
    static uint64_t next;
    static uint32_t count;
    uint64_t now = time_us_64();
    if (reconnect_at && now >= reconnect_at) {
        reconnect_at = 0;
        log_line("MARK USB CONNECT (after software shutdown)");
        tud_connect();
    }
    bool ready = tud_mounted() && eps_open;
    if (!ready || !poke_enabled) {
        if (!ready) {
            was_ready = false;
            count = 0;
        }
        return;
    }
    if (!was_ready) {
        was_ready = true;
        next = now + 1000000;
    }
    if (rx_bytes || count >= 10 || now < next) return;
    count++;
    next = now + 3000000;
    log_line("MARK POKE RequestIdentify #%lu", (unsigned long)count);
    iap_send_request_identify(&iap);
}

void ipod_usb_set_respond(bool on) { iap.respond = on; }
bool ipod_usb_get_respond(void) { return iap.respond; }
void ipod_usb_set_hid_hs(bool hs) { (void)hs; }
void ipod_usb_set_poke(bool on) { poke_enabled = on; }
bool ipod_usb_get_poke(void) { return poke_enabled; }
void ipod_usb_send_identify(void) { iap_send_request_identify(&iap); }
bool ipod_usb_send_payload(const uint8_t *payload, uint16_t len) { return iap_send_payload(&iap, payload, len); }
void ipod_usb_send_report(const uint8_t *report, uint16_t len) { serial_send(report, len); }  // raw bytes

// Line state notification (CDC SERIAL_STATE, as in PL2303) to the 0x81 interrupt endpoint.
static bool send_line_state(void) {
    if (!eps_open || !usbd_edpt_claim(0, EP_INT_IN)) return false;
    const uint8_t n[10] = {0xA1, 0x20, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, line_state, 0x00};
    memcpy(int_buf, n, sizeof(n));
    if (!usbd_edpt_xfer(0, EP_INT_IN, int_buf, sizeof(int_buf))) {
        usbd_edpt_release(0, EP_INT_IN);
        return false;
    }
    return true;
}

void ipod_usb_set_lines(uint8_t state) {
    line_state = state;
    log_line("MARK LINES state=%02X (DCD=%u DSR=%u RI=%u CTS=%u) queued=%d", state, state & 1, (state >> 1) & 1,
             (state >> 3) & 1, (state >> 7) & 1, send_line_state());
}

void ipod_usb_set_ack13(uint8_t status) {
    iap.ack13_status = status;
    log_line("CMD ok ack13=%02X", status);
}

void ipod_usb_set_extra13(const uint8_t *p, uint8_t n) {
    if (n > sizeof(iap.extra13)) n = sizeof(iap.extra13);
    memcpy(iap.extra13, p, n);
    iap.extra13_len = n;
    log_line("CMD ok extra13 len=%u", n);
}

void ipod_usb_set_delay(uint32_t ms) {
    reply_delay_us = ms * 1000;
    log_line("CMD ok delay=%lu ms", (unsigned long)ms);
}

void ipod_usb_reconnect(uint32_t off_ms) {
    log_line("MARK USB DISCONNECT for %lu ms", (unsigned long)off_ms);
    tud_disconnect();
    reconnect_at = time_us_64() + (uint64_t)off_ms * 1000;
}
