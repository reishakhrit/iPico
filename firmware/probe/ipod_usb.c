// Own TinyUSB class driver for iPod interfaces: UAC1 audio (descriptors only)
// and HID for iAP (reception via SET_REPORT, sending via 0x83 endpoint).
// The behaviour repeats ipod_hid.c from ipod-gadget (Andrew Onyshchuk, MIT):
// https://github.com/oandrew/ipod-gadget
#include "ipod_usb.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "device/usbd_pvt.h"
#include "pico/time.h"
#include "iap.h"
#include "log.h"
#include "tusb.h"
#include "usb_descriptors.h"

#define HID_ITF 2
#define TXQ_LEN 32

static iap_ctx_t iap;
static uint8_t cur_alt[8];
static bool hid_ep_open;

// queue of reports “iPod → radio”
static uint8_t txq[TXQ_LEN][IAP_REPORT_MAX];
static uint16_t txq_len[TXQ_LEN];
static uint32_t txq_head, txq_tail;
static bool tx_busy;
static CFG_TUSB_MEM_ALIGN uint8_t tx_buf[IAP_REPORT_MAX];

// receiving control requests
static CFG_TUSB_MEM_ALIGN uint8_t ctl_buf[256];

static uint32_t rx_reports, tx_reports, tx_dropped;

static const char *rcpt_name(uint8_t r) {
    switch (r) {
        case TUSB_REQ_RCPT_DEVICE: return "dev";
        case TUSB_REQ_RCPT_INTERFACE: return "itf";
        case TUSB_REQ_RCPT_ENDPOINT: return "ep";
        default: return "other";
    }
}

static const char *type_name(uint8_t t) {
    switch (t) {
        case TUSB_REQ_TYPE_STANDARD: return "std";
        case TUSB_REQ_TYPE_CLASS: return "class";
        case TUSB_REQ_TYPE_VENDOR: return "vendor";
        default: return "?";
    }
}

static void log_setup(const char *who, const tusb_control_request_t *r) {
    log_line("USB %s SETUP %s/%s/%s bReq=%02X wValue=%04X wIndex=%04X wLength=%u", who,
             r->bmRequestType_bit.direction ? "in" : "out", type_name(r->bmRequestType_bit.type),
             rcpt_name(r->bmRequestType_bit.recipient), r->bRequest, r->wValue, r->wIndex, r->wLength);
}

// ---------------------------------------------------------------- iAP → USB

static void iap_send(const uint8_t *report, uint16_t len) {
    log_trace('>', report, len);
    if (txq_head - txq_tail >= TXQ_LEN) {
        tx_dropped++;
        log_line("USB TX QUEUE FULL, report dropped");
        return;
    }
    uint32_t i = txq_head % TXQ_LEN;
    memcpy(txq[i], report, len);
    txq_len[i] = len;
    txq_head++;
}

void ipod_usb_task(void) {
    if (tx_busy || txq_tail == txq_head || !hid_ep_open || !tud_ready()) return;
    uint32_t i = txq_tail % TXQ_LEN;
    memcpy(tx_buf, txq[i], txq_len[i]);
    if (usbd_edpt_claim(0, IPOD_EP_HID_IN)) {
        if (usbd_edpt_xfer(0, IPOD_EP_HID_IN, tx_buf, txq_len[i])) {
            tx_busy = true;
            txq_tail++;
            tx_reports++;
        } else {
            usbd_edpt_release(0, IPOD_EP_HID_IN);
        }
    }
}

// ---------------------------------------------------------------- Class driver

static void drv_init(void) {}

static bool drv_deinit(void) { return true; }

static void drv_reset(uint8_t rhport) {
    (void)rhport;
    log_line("USB bus reset / configuration cleared");
    memset(cur_alt, 0, sizeof(cur_alt));
    hid_ep_open = false;
    tx_busy = false;
    txq_head = txq_tail = 0;
    iap_reset(&iap);
}

// Take the interface together with all its alternatives and class descriptors.
static uint16_t drv_open(uint8_t rhport, const tusb_desc_interface_t *itf, uint16_t max_len) {
    const uint8_t *p = (const uint8_t *)itf;
    const uint8_t *end = p + max_len;
    uint8_t num = itf->bInterfaceNumber;
    uint16_t len = 0;

    while (p < end && p[0] > 0) {
        if (p[1] == TUSB_DESC_INTERFACE && len > 0 && ((const tusb_desc_interface_t *)p)->bInterfaceNumber != num)
            break;
        if (p[1] == TUSB_DESC_ENDPOINT) {
            const tusb_desc_endpoint_t *ep = (const tusb_desc_endpoint_t *)p;
            if (ep->bEndpointAddress == IPOD_EP_HID_IN && itf->bInterfaceClass == 0x03) {
                if (usbd_edpt_open(rhport, ep)) {
                    hid_ep_open = true;
                } else {
                    log_line("USB ERROR: cannot open EP %02X", ep->bEndpointAddress);
                }
            }
            // isochronous 0x81 is not opened: USB audio is not transmitted
        }
        len = (uint16_t)(len + p[0]);
        p += p[0];
    }
    log_line("USB open itf=%u class=%02X/%02X len=%u%s", num, itf->bInterfaceClass, itf->bInterfaceSubClass,
             len, itf->bInterfaceClass == 0x06 ? "  <-- CONFIG 1 (PTP stub) selected" : "");
    if (num == HID_ITF && itf->bInterfaceClass == 0x03) log_line("MARK CONFIG_2_IPOD_SELECTED");
    return len;
}

static bool hid_request(uint8_t rhport, uint8_t stage, const tusb_control_request_t *r) {
    uint8_t type = r->bmRequestType_bit.type;
    if (type == TUSB_REQ_TYPE_STANDARD && r->bRequest == TUSB_REQ_GET_DESCRIPTOR) {
        if (stage != CONTROL_STAGE_SETUP) return true;
        uint8_t dt = (uint8_t)(r->wValue >> 8);
        if (dt == 0x22) {
            uint16_t dl;
            const uint8_t *d = usbdesc_hid_report(&dl);
            uint16_t n = r->wLength < dl ? r->wLength : dl;
            return tud_control_xfer(rhport, r, (void *)(uintptr_t)d, n);
        }
        if (dt == 0x21) {
            uint16_t n = r->wLength < 9 ? r->wLength : 9;
            return tud_control_xfer(rhport, r, (void *)(uintptr_t)ipod_hid_class_desc(), n);
        }
        return false;
    }
    if (type != TUSB_REQ_TYPE_CLASS) return false;

    switch (r->bRequest) {
        case 0x09:  // SET_REPORT: data from the radio
            if (stage == CONTROL_STAGE_SETUP) {
                uint16_t n = r->wLength < sizeof(ctl_buf) ? r->wLength : sizeof(ctl_buf);
                return tud_control_xfer(rhport, r, ctl_buf, n);
            }
            if (stage == CONTROL_STAGE_DATA) {
                uint16_t n = r->wLength < sizeof(ctl_buf) ? r->wLength : sizeof(ctl_buf);
                rx_reports++;
                log_trace('<', ctl_buf, n);
                uint8_t id = (uint8_t)(r->wValue & 0xFF);
                if (n > 0 && id != 0 && ctl_buf[0] != id) {
                    // The data came without a report ID at the beginning: we add it, as the parser expects.
                    static uint8_t tmp[sizeof(ctl_buf) + 1];
                    tmp[0] = id;
                    memcpy(tmp + 1, ctl_buf, n);
                    log_line("USB SET_REPORT: report ID %02X not in data, prepended", id);
                    iap_on_report(&iap, tmp, (uint16_t)(n + 1));
                } else {
                    iap_on_report(&iap, ctl_buf, n);
                }
            }
            return true;
        case 0x01:  // GET_REPORT: zeros, as in ipod-gadget
            if (stage == CONTROL_STAGE_SETUP) {
                uint16_t n = r->wLength < sizeof(ctl_buf) ? r->wLength : sizeof(ctl_buf);
                memset(ctl_buf, 0, n);
                return tud_control_xfer(rhport, r, ctl_buf, n);
            }
            return true;
        case 0x0A:  // SET_IDLE
            if (stage == CONTROL_STAGE_SETUP) return tud_control_status(rhport, r);
            return true;
        default:
            if (stage == CONTROL_STAGE_SETUP) log_line("USB HID class request %02X not supported -> STALL", r->bRequest);
            return false;
    }
}

// Requests to audio interfaces and audio endpoints (frequency, etc.): accepted and logged.
static bool audio_request(uint8_t rhport, uint8_t stage, const tusb_control_request_t *r) {
    if (r->bmRequestType_bit.type != TUSB_REQ_TYPE_CLASS) return false;
    uint16_t n = r->wLength < sizeof(ctl_buf) ? r->wLength : sizeof(ctl_buf);
    if (stage == CONTROL_STAGE_SETUP) {
        if (n == 0) return tud_control_status(rhport, r);
        if (r->bmRequestType_bit.direction == TUSB_DIR_IN) memset(ctl_buf, 0, n);
        return tud_control_xfer(rhport, r, ctl_buf, n);
    }
    if (stage == CONTROL_STAGE_DATA && r->bmRequestType_bit.direction == TUSB_DIR_OUT) {
        log_line("USB audio class data:");
        log_trace('a', ctl_buf, n);
    }
    return true;
}

static bool drv_control_xfer_cb(uint8_t rhport, uint8_t stage, const tusb_control_request_t *r) {
    if (stage == CONTROL_STAGE_SETUP) log_setup("drv", r);

    uint8_t rcpt = r->bmRequestType_bit.recipient;
    if (rcpt == TUSB_REQ_RCPT_INTERFACE) {
        uint8_t itf = (uint8_t)(r->wIndex & 0xFF);
        if (r->bmRequestType_bit.type == TUSB_REQ_TYPE_STANDARD) {
            if (r->bRequest == TUSB_REQ_SET_INTERFACE) {
                if (stage == CONTROL_STAGE_SETUP) {
                    if (itf < sizeof(cur_alt)) cur_alt[itf] = (uint8_t)r->wValue;
                    log_line("USB SET_INTERFACE itf=%u alt=%u%s", itf, r->wValue,
                             (itf == 1 && r->wValue == 1) ? "  <-- audio stream requested" : "");
                    return tud_control_status(rhport, r);
                }
                return true;
            }
            if (r->bRequest == TUSB_REQ_GET_INTERFACE) {
                if (stage == CONTROL_STAGE_SETUP) {
                    ctl_buf[0] = itf < sizeof(cur_alt) ? cur_alt[itf] : 0;
                    return tud_control_xfer(rhport, r, ctl_buf, 1);
                }
                return true;
            }
        }
        if (itf == HID_ITF) return hid_request(rhport, stage, r);
        return audio_request(rhport, stage, r);
    }
    if (rcpt == TUSB_REQ_RCPT_ENDPOINT) return audio_request(rhport, stage, r);
    return false;
}

static bool drv_xfer_cb(uint8_t rhport, uint8_t ep_addr, xfer_result_t result, uint32_t xferred) {
    (void)rhport;
    if (ep_addr == IPOD_EP_HID_IN) {
        tx_busy = false;
        if (result != XFER_RESULT_SUCCESS) log_line("USB EP83 xfer result=%d bytes=%lu", result, (unsigned long)xferred);
    }
    return true;
}

static const usbd_class_driver_t ipod_driver = {
#if CFG_TUSB_DEBUG >= 2
    .name = "IPOD",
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
    return &ipod_driver;
}

// Vendor requests and events

// Vendor requests (0x40 etc.): we record and answer without refusal, as ipod-gadget does.
bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, const tusb_control_request_t *r) {
    uint16_t n = r->wLength < sizeof(ctl_buf) ? r->wLength : sizeof(ctl_buf);
    if (stage == CONTROL_STAGE_SETUP) {
        log_setup("vendor", r);
        if (r->bRequest == 0x40) log_line("MARK APPLE_VENDOR_40 wValue=%04X wIndex=%04X", r->wValue, r->wIndex);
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

// Initialization

static void iap_log(const char *fmt, ...) {
    char line[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    log_line("%s", line);
}

void ipod_usb_init(bool respond) { iap_init(&iap, respond, iap_send, iap_log); }

void ipod_usb_stats(uint32_t *rx, uint32_t *tx, uint32_t *drop) {
    *rx = rx_reports;
    *tx = tx_reports;
    *drop = tx_dropped;
}

// ---------------------------------------------------------------- “push” and console commands

#ifndef PROBE_POKE
#define PROBE_POKE 0
#endif

static bool poke_enabled = PROBE_POKE;
static uint64_t reconnect_at;  // 0 – no reconnection planned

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

    bool ready = tud_mounted() && hid_ep_open;
    if (!ready || !poke_enabled) {
        was_ready = ready && was_ready;
        if (!ready) count = 0;
        return;
    }
    if (!was_ready) {
        was_ready = true;
        next = now + 1000000;
    }
    if (rx_reports || count >= 10 || now < next) return;
    count++;
    next = now + 3000000;
    log_line("MARK POKE RequestIdentify #%lu", (unsigned long)count);
    iap_send_request_identify(&iap);
}

void ipod_usb_set_respond(bool on) { iap.respond = on; }
void ipod_usb_set_hid_hs(bool hs) {
    usbdesc_set_hid_hs(hs);
    iap.hid_hs = hs;
}
bool ipod_usb_get_respond(void) { return iap.respond; }
void ipod_usb_set_poke(bool on) { poke_enabled = on; }
bool ipod_usb_get_poke(void) { return poke_enabled; }

void ipod_usb_send_identify(void) { iap_send_request_identify(&iap); }

bool ipod_usb_send_payload(const uint8_t *payload, uint16_t len) { return iap_send_payload(&iap, payload, len); }

void ipod_usb_send_report(const uint8_t *report, uint16_t len) {
    if (len > IAP_REPORT_MAX) len = IAP_REPORT_MAX;
    iap_send(report, len);
}

void ipod_usb_reconnect(uint32_t off_ms) {
    log_line("MARK USB DISCONNECT for %lu ms", (unsigned long)off_ms);
    tud_disconnect();
    reconnect_at = time_us_64() + (uint64_t)off_ms * 1000;
}

void ipod_usb_set_lines(uint8_t state) { log_line("CMD note: lines %02X – PL2303 mode only", state); }
void ipod_usb_set_delay(uint32_t ms) { log_line("CMD note: delay %lu - PL2303 mode only", (unsigned long)ms); }
void ipod_usb_set_ack13(uint8_t status) { iap.ack13_status = status; }
void ipod_usb_set_extra13(const uint8_t *p, uint8_t n) {
    if (n > sizeof(iap.extra13)) n = sizeof(iap.extra13);
    memcpy(iap.extra13, p, n);
    iap.extra13_len = n;
}
