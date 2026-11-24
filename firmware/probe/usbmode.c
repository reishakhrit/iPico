#include "usbmode.h"

#include <string.h>

#include "ipod_usb.h"
#include "log.h"
#include "pico/time.h"
#include "pl2303.h"
#include "ext.h"
#include "rules.h"
#include "tusb.h"
#include "usb_descriptors.h"

static usbmode_t mode;
static uint64_t reconnect_at;
static bool combo_pl_first;

void usbmode_set_combo_pl_first(bool on) {
    combo_pl_first = on;
    ipod_usb_set_hid_itf(on ? 3 : 2);
}
bool usbmode_get_combo_pl_first(void) { return combo_pl_first; }

void usbmode_set(usbmode_t m) { mode = m; }
usbmode_t usbmode_get(void) { return mode; }
const char *usbmode_name(void) { return mode == USBMODE_PL2303 ? "pl2303" : mode == USBMODE_COMBO ? "combo" : "ipod"; }

// ---------------------------------------------------------------- TinyUSB callbacks

const uint8_t *tud_descriptor_device_cb(void) {
    log_line("USB GET_DESCRIPTOR device (%s)", usbmode_name());
    if (mode == USBMODE_COMBO) return ipod_desc_device_combo();
    return mode == USBMODE_PL2303 ? pl_desc_device() : ipod_desc_device();
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    log_line("USB GET_DESCRIPTOR configuration index=%u", index);
    if (mode == USBMODE_COMBO) {
        if (index != 0) return NULL;
        uint16_t n;
        const uint8_t *itf = pl_combo_itf(combo_pl_first ? 0 : 3, &n);
        return ipod_desc_config_combo(itf, n, combo_pl_first);
    }
    return mode == USBMODE_PL2303 ? pl_desc_config(index) : ipod_desc_config(index);
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    static uint16_t out[1 + 48];
    log_line("USB GET_DESCRIPTOR string index=%u lang=%04X", index, langid);
    uint8_t n;
    if (index == 0) {
        out[1] = 0x0409;
        n = 1;
    } else {
        const char *s = mode == USBMODE_PL2303 ? pl_desc_string(index) : ipod_desc_string(index);
        if (!s) return NULL;
        n = (uint8_t)strlen(s);
        if (n > 48) n = 48;
        for (uint8_t i = 0; i < n; i++) out[1 + i] = (uint8_t)s[i];
    }
    out[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * n + 2));
    return out;
}

// Both drivers are always registered: each takes only its own interfaces.
usbd_class_driver_t const *usbd_app_driver_get_cb(uint8_t *driver_count) {
    static usbd_class_driver_t drivers[2];
    drivers[0] = ipod_driver;
    drivers[1] = pl_driver;
    *driver_count = 2;
    return drivers;
}

bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, const tusb_control_request_t *r) {
    // combo: PL2303 register requests (bRequest 0x01) - to the bridge, the rest (Apple 0x40, etc.) - iPod
    bool pl = mode == USBMODE_PL2303 || (mode == USBMODE_COMBO && r->bRequest == 0x01);
    return pl ? pl_vendor_xfer(rhport, stage, r) : ipod_vendor_xfer(rhport, stage, r);
}

void tud_mount_cb(void) { log_line("USB MOUNTED (configured, %s)", usbmode_name()); }
void tud_umount_cb(void) { log_line("USB UNMOUNTED"); }
void tud_suspend_cb(bool remote_wakeup_en) { log_line("USB SUSPEND rwu=%d", remote_wakeup_en); }
void tud_resume_cb(void) { log_line("USB RESUME"); }

// ---------------------------------------------------------------- Actions

void usbmode_reconnect(uint32_t off_ms) {
    if (!tud_inited()) return;  // before USB starts (startup script) there is nothing to reconnect
    log_line("MARK USB DISCONNECT for %lu ms", (unsigned long)off_ms);
    tud_disconnect();
    reconnect_at = time_us_64() + (uint64_t)off_ms * 1000;
}

static void rules_send(const uint8_t *payload, uint16_t len) { usbmode_send_payload(payload, len); }

void usbmode_task(void) {
    if (reconnect_at && time_us_64() >= reconnect_at) {
        reconnect_at = 0;
        log_line("MARK USB CONNECT (%s)", usbmode_name());
        tud_connect();
    }
    ipod_usb_task();
    ipod_usb_poke();
    pl_task();
    pl_poke();
    rules_task(rules_send);
    ext_tick(usbmode_iap(), time_us_64());
}

// combo: sends to both HID and the serial port — the car listens to the one it needs.
bool usbmode_send_payload(const uint8_t *p, uint16_t len) {
    if (mode == USBMODE_COMBO) return pl_send_payload(p, len) & ipod_usb_send_payload(p, len);
    return mode == USBMODE_PL2303 ? pl_send_payload(p, len) : ipod_usb_send_payload(p, len);
}

void usbmode_send_identify(void) {
    if (mode != USBMODE_IPOD) pl_send_identify();
    if (mode != USBMODE_PL2303) ipod_usb_send_identify();
}

// respond and poke are shared by both modes: they change in both at once.
void usbmode_set_respond(bool on) {
    ipod_usb_set_respond(on);
    pl_set_respond(on);
}
bool usbmode_get_respond(void) { return mode == USBMODE_PL2303 ? pl_get_respond() : ipod_usb_get_respond(); }

void usbmode_set_poke(bool on) {
    ipod_usb_set_poke(on);
    pl_set_poke(on);
}
bool usbmode_get_poke(void) { return mode == USBMODE_PL2303 ? pl_get_poke() : ipod_usb_get_poke(); }

void usbmode_stats(uint32_t *rx, uint32_t *tx, uint32_t *drop) {
    if (mode == USBMODE_IPOD) {
        ipod_usb_stats(rx, tx, drop);
    } else {
        pl_stats(rx, tx, drop);
        if (mode == USBMODE_COMBO) {  // + HID reports
            uint32_t a, b, c;
            ipod_usb_stats(&a, &b, &c);
            *rx += a;
            *tx += b;
            *drop += c;
        }
    }
}

iap_ctx_t *usbmode_iap(void) { return mode == USBMODE_IPOD ? ipod_usb_iap() : pl_iap(); }
