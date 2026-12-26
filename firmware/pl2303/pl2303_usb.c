// USB class driver of the bridge: endpoints, class requests, line states.
#include "pl2303_internal.h"

#include <string.h>

#include "log.h"

// The actual endpoint numbers are taken from the descriptor on open (in combo mode they differ).
uint8_t ep_int = EP_INT_IN, ep_out = EP_BULK_OUT, ep_in = EP_BULK_IN;
bool eps_open;
static CFG_TUSB_MEM_ALIGN uint8_t rx_buf[BULK_SIZE];
static CFG_TUSB_MEM_ALIGN uint8_t int_buf[10];
static uint8_t line_coding[7] = {0x80, 0x25, 0x00, 0x00, 0x00, 0x00, 0x08};  // 9600 8N1
uint8_t line_state;  // DCD 0x01, DSR 0x02, RI 0x08, CTS 0x80 (as in the pl2303 driver)

static void arm_rx(void) {
    if (eps_open && usbd_edpt_claim(0, ep_out)) {
        if (!usbd_edpt_xfer(0, ep_out, rx_buf, BULK_SIZE)) usbd_edpt_release(0, ep_out);
    }
}

bool send_line_state(void) {
    if (!eps_open || !usbd_edpt_claim(0, ep_int)) return false;
    const uint8_t n[10] = {0xA1, 0x20, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, line_state, 0x00};
    memcpy(int_buf, n, sizeof(n));
    if (!usbd_edpt_xfer(0, ep_int, int_buf, sizeof(int_buf))) {
        usbd_edpt_release(0, ep_int);
        return false;
    }
    return true;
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
