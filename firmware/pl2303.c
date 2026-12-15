// "Y-cable BMW" mode: Pico appears as a USB bridge → serial port Prolific PL2303
// (as reported by the regular Y-cable BMW/MINI and as the Yatour CBT300-BMW adapter, see
// docs/yatour-cbt300.md), and by "serial port" speaks like iPod over iAP (FF 55 …).
// Bytes from the radio arrive at bulk OUT 0x02, answers go to bulk IN 0x83, endpoint 0x81 — line states.
// TinyUSB callbacks are called by the usbmode.c mode manager.
#include "pl2303.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "iap.h"
#include "log.h"
#include "pico/bootrom.h"
#include "pico/time.h"
#include "ext.h"
#include "rules.h"
#include "tusb.h"

#define EP_INT_IN 0x81
#define EP_BULK_OUT 0x02
#define EP_BULK_IN 0x83
// The actual endpoint numbers are taken from the descriptor on open (in combo mode they differ).
static uint8_t ep_int = EP_INT_IN, ep_out = EP_BULK_OUT, ep_in = EP_BULK_IN;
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

// ---------------------------------------------------------------- State

static iap_ctx_t iap;
static bool eps_open;
static CFG_TUSB_MEM_ALIGN uint8_t rx_buf[BULK_SIZE];
static CFG_TUSB_MEM_ALIGN uint8_t tx_buf[BULK_SIZE];
static CFG_TUSB_MEM_ALIGN uint8_t int_buf[10];
static CFG_TUSB_MEM_ALIGN uint8_t ctl_buf[64];
static uint8_t line_coding[7] = {0x80, 0x25, 0x00, 0x00, 0x00, 0x00, 0x08};  // 9600 8N1
static bool tx_busy;
static uint8_t line_state;  // DCD 0x01, DSR 0x02, RI 0x08, CTS 0x80 (as in the pl2303 driver)

// Replies to the PL2303 register vendor readings (wValue → byte); the rest is 0.
#define VREG_MAX 8
static struct {
    uint16_t wvalue;
    uint8_t value;
} vregs[VREG_MAX];
static int nvregs;

#define TXF_SIZE 4096  // power of two
static uint8_t txf[TXF_SIZE];
static uint32_t txf_head, txf_tail;
static uint32_t rx_bytes, tx_bytes, tx_dropped;

// Response delay: a real iPod at 19200 baud will not answer before the car's packet reaches it over the wire.
static uint32_t reply_delay_us = 30000;
static uint64_t tx_not_before;

static bool poke_enabled;
static bool bootsel_request;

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
    if (eps_open && usbd_edpt_claim(0, ep_out)) {
        if (!usbd_edpt_xfer(0, ep_out, rx_buf, BULK_SIZE)) usbd_edpt_release(0, ep_out);
    }
}

static bool send_line_state(void) {
    if (!eps_open || !usbd_edpt_claim(0, ep_int)) return false;
    const uint8_t n[10] = {0xA1, 0x20, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, line_state, 0x00};
    memcpy(int_buf, n, sizeof(n));
    if (!usbd_edpt_xfer(0, ep_int, int_buf, sizeof(int_buf))) {
        usbd_edpt_release(0, ep_int);
        return false;
    }
    return true;
}

void pl_task(void) {
    if (bootsel_request) {
        log_line("MARK 1200 baud: reboot to BOOTSEL");
        uint64_t until = time_us_64() + 200000;
        while (time_us_64() < until) log_flush();
        reset_usb_boot(0, 0);
    }
    if (tx_busy || txf_tail == txf_head || !eps_open || !tud_ready()) return;
    if (time_us_64() < tx_not_before) return;
    uint32_t n = txf_head - txf_tail;
    if (n > BULK_SIZE) n = BULK_SIZE;
    for (uint32_t i = 0; i < n; i++) tx_buf[i] = txf[(txf_tail + i) & (TXF_SIZE - 1)];
    if (usbd_edpt_claim(0, ep_in)) {
        if (usbd_edpt_xfer(0, ep_in, tx_buf, (uint16_t)n)) {
            tx_busy = true;
            txf_tail += n;
            tx_bytes += n;
        } else {
            usbd_edpt_release(0, ep_in);
        }
    }
}

// ---------------------------------------------------------------- Class driver

static void drv_init(void) {}
static bool drv_deinit(void) { return true; }

static void drv_reset(uint8_t rhport) {
    (void)rhport;
    eps_open = false;
    tx_busy = false;
    txf_head = txf_tail = 0;
    iap_reset(&iap);
}

// Only the 0xFF vendor interface is taken (iPod interfaces go to the ipod_usb.c driver).
static uint16_t drv_open(uint8_t rhport, const tusb_desc_interface_t *itf, uint16_t max_len) {
    if (itf->bInterfaceClass != 0xFF) return 0;
    const uint8_t *p = (const uint8_t *)itf;
    const uint8_t *end = p + max_len;
    uint16_t len = 0;
    uint8_t opened = 0;
    while (p < end && p[0] > 0) {
        if (p[1] == TUSB_DESC_INTERFACE && len > 0) break;
        if (p[1] == TUSB_DESC_ENDPOINT) {
            const tusb_desc_endpoint_t *ep = (const tusb_desc_endpoint_t *)p;
            if (ep->bmAttributes.xfer == TUSB_XFER_INTERRUPT) ep_int = ep->bEndpointAddress;
            else if (ep->bEndpointAddress & 0x80) ep_in = ep->bEndpointAddress;
            else ep_out = ep->bEndpointAddress;
            if (usbd_edpt_open(rhport, ep)) opened++;
            else log_line("USB ERROR: cannot open EP %02X", p[2]);
        }
        len = (uint16_t)(len + p[0]);
        p += p[0];
    }
    eps_open = opened == 3;
    log_line("MARK PL2303_CONFIGURED eps=%u", opened);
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
                // “Touch 1200 baud” (like Arduino): open the Pico port at 1200 — enter firmware mode
                // without UART module and without button: stty -f /dev/cu.usbserial-XXXX 1200
                if (baud == 1200) bootsel_request = true;
            }
            return true;
        case 0x21:  // GET_LINE_CODING
            if (stage == CONTROL_STAGE_SETUP) return tud_control_xfer(rhport, r, line_coding, sizeof(line_coding));
            return true;
        case 0x22:  // SET_CONTROL_LINE_STATE
            if (stage == CONTROL_STAGE_SETUP) {
                log_line("MARK SET_CONTROL_LINE_STATE DTR=%u RTS=%u", r->wValue & 1, (r->wValue >> 1) & 1);
                return tud_control_status(rhport, r);
            }
            return true;
        case 0x23:  // SEND_BREAK
            if (stage == CONTROL_STAGE_SETUP) {
                log_line("MARK SEND_BREAK %u", r->wValue);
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
    if (ep_addr == ep_out) {
        if (result == XFER_RESULT_SUCCESS && xferred) {
            rx_bytes += xferred;
            log_trace('{', rx_buf, (uint16_t)xferred);  // "{" — bytes from the radio
            iap_on_serial(&iap, rx_buf, (uint16_t)xferred);
        }
        arm_rx();
    } else if (ep_addr == ep_in) {
        tx_busy = false;
    } else if (ep_addr == ep_int) {
        log_line("MARK LINES delivered result=%d", result);
    }
    return true;
}

const usbd_class_driver_t pl_driver = {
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

// PL2303 (0x40/0xC0, bRequest 0x01): read and write registers of the chip.
// Reads are answered from the vreg table (otherwise 0); everything is written to the log.
bool pl_vendor_xfer(uint8_t rhport, uint8_t stage, const tusb_control_request_t *r) {
    uint16_t n = r->wLength < sizeof(ctl_buf) ? r->wLength : sizeof(ctl_buf);
    if (stage == CONTROL_STAGE_SETUP) {
        if (n == 0) {
            log_line("USB vendor out bReq=%02X wValue=%04X wIndex=%04X", r->bRequest, r->wValue, r->wIndex);
            return tud_control_status(rhport, r);
        }
        if (r->bmRequestType_bit.direction == TUSB_DIR_IN) {
            memset(ctl_buf, 0, n);
            for (int i = 0; i < nvregs; i++)
                if (vregs[i].wvalue == r->wValue) ctl_buf[0] = vregs[i].value;
            log_line("USB vendor in bReq=%02X wValue=%04X wIndex=%04X wLength=%u -> %02X", r->bRequest, r->wValue,
                     r->wIndex, r->wLength, ctl_buf[0]);
        } else {
            log_line("USB vendor out bReq=%02X wValue=%04X wIndex=%04X wLength=%u", r->bRequest, r->wValue,
                     r->wIndex, r->wLength);
        }
        return tud_control_xfer(rhport, r, ctl_buf, n);
    }
    if (stage == CONTROL_STAGE_DATA && r->bmRequestType_bit.direction == TUSB_DIR_OUT) log_trace('v', ctl_buf, n);
    return true;
}

// ---------------------------------------------------------------- Control (console)

static void iap_log(const char *fmt, ...) {
    char line[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    log_line("%s", line);
}

void pl_init(bool respond, bool poke) {
    iap_init(&iap, respond, serial_send, iap_log);
    iap.serial = true;
    iap.hook = rules_on_packet;
    iap.ext = ext_handle;  // iPod emulation for MINI is on by default (mini off — turn off)
    poke_enabled = poke;
}

void pl_stats(uint32_t *rx, uint32_t *tx, uint32_t *drop) {
    *rx = rx_bytes;
    *tx = tx_bytes;
    *drop = tx_dropped;
}

// RequestIdentify, while the car is silent: 1 s after the port setup, then every 3 s, up to 10 times.
void pl_poke(void) {
    static bool was_ready;
    static uint64_t next;
    static uint32_t count;
    uint64_t now = time_us_64();
    bool ready = tud_mounted() && eps_open;
    if (!ready) {
        was_ready = false;
        count = 0;
        return;
    }
    if (!poke_enabled) return;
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

void pl_set_respond(bool on) { iap.respond = on; }
bool pl_get_respond(void) { return iap.respond; }
void pl_set_poke(bool on) { poke_enabled = on; }
bool pl_get_poke(void) { return poke_enabled; }
void pl_send_identify(void) { iap_send_request_identify(&iap); }
bool pl_send_payload(const uint8_t *payload, uint16_t len) { return iap_send_payload(&iap, payload, len); }
void pl_send_raw(const uint8_t *data, uint16_t len) { serial_send(data, len); }

void pl_set_lines(uint8_t state) {
    line_state = state;
    log_line("MARK LINES state=%02X (DCD=%u DSR=%u RI=%u CTS=%u) queued=%d", state, state & 1, (state >> 1) & 1,
             (state >> 3) & 1, (state >> 7) & 1, send_line_state());
}
uint8_t pl_get_lines(void) { return line_state; }

void pl_set_delay(uint32_t ms) { reply_delay_us = ms * 1000; }
uint32_t pl_get_delay(void) { return reply_delay_us / 1000; }

bool pl_set_vreg(uint16_t wvalue, uint8_t value) {
    for (int i = 0; i < nvregs; i++)
        if (vregs[i].wvalue == wvalue) {
            vregs[i].value = value;
            return true;
        }
    if (nvregs >= VREG_MAX) return false;
    vregs[nvregs].wvalue = wvalue;
    vregs[nvregs].value = value;
    nvregs++;
    return true;
}

void pl_clear_vregs(void) { nvregs = 0; }

void pl_print(void) {
    log_line("DESC pl2303 VID %04X PID %04X bcdDevice %04X bcdUSB %04X iSerial=%u lines=%02X delay=%lu ms",
             device_desc.idVendor, device_desc.idProduct, device_desc.bcdDevice, device_desc.bcdUSB,
             device_desc.iSerialNumber, line_state, (unsigned long)(reply_delay_us / 1000));
    for (uint8_t i = 1; i <= 3; i++) log_line("DESC str[%u] = \"%s\"", i, strings[i]);
    for (int i = 0; i < nvregs; i++) log_line("DESC vreg %04X -> %02X", vregs[i].wvalue, vregs[i].value);
}

iap_ctx_t *pl_iap(void) { return &iap; }
