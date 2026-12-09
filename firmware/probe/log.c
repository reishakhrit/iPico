#include "log.h"
#include "loglevel.h"
#include "rec.h"
#include "logline.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/uart.h"
#include "pico/binary_info.h"
#include "pico/time.h"

#ifndef PROBE_UART_BAUD
#define PROBE_UART_BAUD 115200
#endif

#define LOG_UART uart0
#define LOG_TX_PIN 0     // GP0 = board pin 1
#define LOG_RX_PIN 1     // GP1 = board pin 2 (console commands)
#define LOG_BUF_SIZE 16384  // power of two

static char buf[LOG_BUF_SIZE];
static volatile uint32_t head;  // record
static volatile uint32_t tail;  // read
static volatile uint32_t dropped;
static volatile uint32_t dropped_reported;
static volatile uint32_t tail_ble;  // read for BLE (separate from UART)
static volatile bool ble_on;
#define INJ_SIZE 256  // power of two
static volatile uint8_t inj[INJ_SIZE];
static volatile uint32_t inj_head, inj_tail;
static bool quiet;  // do not write detailed TinyUSB debugging

void log_set_quiet(bool on) { quiet = on; }
bool log_get_quiet(void) { return quiet; }

void log_init(void) {
    bi_decl(bi_2pins_with_func(LOG_TX_PIN, LOG_RX_PIN, GPIO_FUNC_UART));
    uart_init(LOG_UART, PROBE_UART_BAUD);
    gpio_set_function(LOG_TX_PIN, GPIO_FUNC_UART);
    gpio_set_function(LOG_RX_PIN, GPIO_FUNC_UART);
    gpio_pull_up(LOG_RX_PIN);  // without an adapter, the input does not “hum”
}

// Put bytes into the buffer; if there is not enough space, the whole line is discarded.
static void put(const char *s, uint32_t n) {
    uint32_t irq = save_and_disable_interrupts();
    uint32_t used = head - tail;
    if (n > LOG_BUF_SIZE - used) {
        dropped += n;
    } else {
        for (uint32_t i = 0; i < n; i++) buf[(head + i) & (LOG_BUF_SIZE - 1)] = s[i];
        head += n;
    }
    restore_interrupts(irq);
}

static uint32_t stamp(char *out, uint32_t cap) {
    int n = snprintf(out, cap, "%10llu ", (unsigned long long)time_us_64());
    return (n > 0 && (uint32_t)n < cap) ? (uint32_t)n : 0;
}

// Identical consecutive decoded iAP lines (the head unit's routine poll) are printed once; a count line follows
// when a different line comes (IPICO-161). The text is kept without its time stamp.
static char rep_text[160];   // text of the last printed iAP line (without the time stamp)
static bool rep_have;        // rep_text is valid (the last printed line was an iAP line)
static uint32_t rep_count;   // identical copies not printed yet

// cap is the size of the buffer line points to (a pointer has no size: sizeof would be 4 here, IPICO-161 review).
static void emit_line(char *line, size_t cap, uint32_t text, uint32_t m) {
    bool recorded = loglevel_of(line + text) <= 1;  // the flight recorder gets the level-1 tier whatever the output level
    bool shown = loglevel_pass(line + text);        // output: the logging level decides
    size_t n = logline_finish(line, cap, text, m);
    if (recorded) rec_text(line, n);  // copy to memory that survives the reset
    if (shown) put(line, n);
}

static void flush_repeats(void) {
    if (!rep_count) return;
    char out[96];
    uint32_t n = stamp(out, sizeof(out));
    int m = snprintf(out + n, sizeof(out) - n - 2, "iap: the line above repeated %lu more times", (unsigned long)rep_count);
    rep_count = 0;
    emit_line(out, sizeof(out), n, m > 0 ? (uint32_t)m : 0);
}

void log_line(const char *fmt, ...) {
    char line[256];
    uint32_t n = stamp(line, sizeof(line));
    va_list ap;
    va_start(ap, fmt);
    int m = vsnprintf(line + n, sizeof(line) - n - 2, fmt, ap);
    va_end(ap);
    if (m < 0) m = 0;
    uint32_t text = n;  // the text starts here; it is NUL-terminated until the line ends are added
    // Collapse only below level 2: at level 2 every line is printed (IPICO-161 decision); a pending count line is flushed first.
    if (strncmp(line + text, "iap", 3) == 0 && loglevel_get() < 2) {
        if (rep_have && strcmp(line + text, rep_text) == 0) {  // identical routine line: count it, print nothing
            rep_count++;
            return;
        }
        flush_repeats();
        strncpy(rep_text, line + text, sizeof(rep_text) - 1);
        rep_text[sizeof(rep_text) - 1] = 0;
        rep_have = true;  // the first line is printed at once; the next identical ones are counted
        emit_line(line, sizeof(line), text, (uint32_t)m);
        return;
    }
    flush_repeats();
    rep_have = false;  // any other line ends the run of identical iAP lines
    emit_line(line, sizeof(line), text, (uint32_t)m);
}

void log_trace(char dir, const uint8_t *data, uint16_t len) {
    if (loglevel_get() < 2) return;  // byte dumps of USB — debug only
    static const char hex[] = "0123456789ABCDEF";
    char line[16 + 2 + 3 * 256 + 2];
    uint32_t n = stamp(line, sizeof(line));
    line[n++] = dir;
    for (uint16_t i = 0; i < len && i < 256; i++) {
        line[n++] = ' ';
        line[n++] = hex[data[i] >> 4];
        line[n++] = hex[data[i] & 0xF];
    }
    line[n++] = '\r';
    line[n++] = '\n';
    put(line, n);
}

int log_raw_printf(const char *fmt, ...) {
    if (quiet) return 0;
    char text[192];
    va_list ap;
    va_start(ap, fmt);
    int m = vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    if (m < 0) return m;
    uint32_t n = (uint32_t)m < sizeof(text) ? (uint32_t)m : sizeof(text) - 1;
    put(text, n);
    return m;
}

void log_flush(void) {
    if (dropped != dropped_reported) {
        uint32_t d = dropped;
        dropped_reported = d;
        log_line("LOG OVERFLOW dropped_total=%lu bytes", (unsigned long)d);
    }
    while (tail != head && uart_is_writable(LOG_UART)) {
        uart_putc_raw(LOG_UART, buf[tail & (LOG_BUF_SIZE - 1)]);
        tail++;
    }
}

uint32_t log_dropped(void) { return dropped; }

int log_getc(void) {
    if (inj_tail != inj_head) return inj[inj_tail++ & (INJ_SIZE - 1)];
    return uart_is_readable(LOG_UART) ? (int)uart_getc(LOG_UART) : -1;
}

void log_inject(const uint8_t *data, uint16_t len) {
    for (uint16_t i = 0; i < len; i++) {
        if (inj_head - inj_tail >= INJ_SIZE) break;  // Overflow: excess discarded
        inj[inj_head & (INJ_SIZE - 1)] = data[i];
        inj_head++;
    }
}

// Header for a new BLE client: the level and a marker before the replayed history (IPICO-60: replay is not new events).
static char ble_pre[128];
static uint8_t ble_pre_len, ble_pre_pos;

void log_ble_attach(bool on) {
    uint32_t h = head;
    tail_ble = h >= 4096 ? h - 4096 : 0;  // last 4 KB of history
    ble_on = on;
    ble_pre_pos = 0;
    ble_pre_len = 0;
    if (on) {
        int k = snprintf(ble_pre, sizeof ble_pre, "LOGLEVEL %u (%s)\r\n---- replay of the last 4 KB follows ----\r\n",
                         (unsigned)loglevel_get(), loglevel_name(loglevel_get()));
        ble_pre_len = k > 0 && (size_t)k < sizeof ble_pre ? (uint8_t)k : 0;
    }
}

// The data window not yet overwritten by writing: [head - SIZE, head). A lagging client skips old data.
static uint32_t ble_lo(uint32_t h) { return h > LOG_BUF_SIZE ? h - LOG_BUF_SIZE : 0; }

bool log_ble_pending(void) { return ble_on && (ble_pre_pos < ble_pre_len || tail_ble != head); }

uint16_t log_ble_read(uint8_t *out, uint16_t max) {
    uint16_t k = 0;
    while (ble_pre_pos < ble_pre_len && k < max) out[k++] = (uint8_t)ble_pre[ble_pre_pos++];
    uint32_t h = head;
    uint32_t t = tail_ble;
    uint32_t lo = ble_lo(h);
    if ((int32_t)(t - lo) < 0) t = lo;
    uint32_t n = h - t;
    if (n > (uint32_t)(max - k)) n = (uint32_t)(max - k);
    for (uint32_t i = 0; i < n; i++) out[k + i] = (uint8_t)buf[(t + i) & (LOG_BUF_SIZE - 1)];
    tail_ble = t + n;
    return (uint16_t)(k + n);
}
