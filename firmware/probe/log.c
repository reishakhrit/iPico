#include "log.h"

#include <stdarg.h>
#include <stdio.h>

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

void log_line(const char *fmt, ...) {
    char line[256];
    uint32_t n = stamp(line, sizeof(line));
    va_list ap;
    va_start(ap, fmt);
    int m = vsnprintf(line + n, sizeof(line) - n - 2, fmt, ap);
    va_end(ap);
    if (m < 0) m = 0;
    n += (uint32_t)m;
    if (n > sizeof(line) - 3) n = sizeof(line) - 3;
    line[n++] = '\r';
    line[n++] = '\n';
    put(line, n);
}

void log_trace(char dir, const uint8_t *data, uint16_t len) {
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

int log_getc(void) { return uart_is_readable(LOG_UART) ? (int)uart_getc(LOG_UART) : -1; }
