// "Y-cable BMW" mode: Pico appears as a USB bridge → serial port Prolific PL2303
// (as reported by the regular Y-cable BMW/MINI and as the Yatour CBT300-BMW adapter, see
// docs/yatour-cbt300.md), and by "serial port" speaks like iPod over iAP (FF 55 …).
// Bytes from the radio arrive at bulk OUT 0x02, answers go to bulk IN 0x83, endpoint 0x81 — line states.
// TinyUSB callbacks are called by the usbmode.c mode manager.
#include "pl2303_internal.h"

#include <stdarg.h>
#include <stdio.h>

#include "ext.h"
#include "log.h"
#include "pico/bootrom.h"
#include "pico/time.h"
#include "rules.h"

// ---------------------------------------------------------------- State

iap_ctx_t iap;
static CFG_TUSB_MEM_ALIGN uint8_t tx_buf[BULK_SIZE];
bool tx_busy;

#define TXF_SIZE 4096  // power of two
static uint8_t txf[TXF_SIZE];
uint32_t txf_head, txf_tail;
uint32_t rx_bytes, tx_bytes, tx_dropped;

// Response delay: a real iPod at 19200 baud will not answer before the car's packet reaches it over the wire.
uint32_t reply_delay_us = 30000;
static uint64_t tx_not_before;

static bool poke_enabled;
bool bootsel_request;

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

iap_ctx_t *pl_iap(void) { return &iap; }
