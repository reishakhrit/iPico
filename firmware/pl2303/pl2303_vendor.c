// Vendor requests of the PL2303 (its registers) and the status lines of the bridge.
#include "pl2303_internal.h"

#include <string.h>

#include "log.h"

static CFG_TUSB_MEM_ALIGN uint8_t ctl_buf[64];

// Replies to the PL2303 register vendor readings (wValue → byte); the rest is 0.
#define VREG_MAX 8
static struct {
    uint16_t wvalue;
    uint8_t value;
} vregs[VREG_MAX];
static int nvregs;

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
