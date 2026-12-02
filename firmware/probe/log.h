// Probe log: ring buffer in RAM, output to UART0 without blocking the main loop.
#ifndef PROBE_LOG_H
#define PROBE_LOG_H

#include <stdbool.h>
#include <stdint.h>

void log_init(void);

// Line with a time stamp (us since launch) and a line break.
void log_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// Trace line in the ipod program format: "<label> < 09 00 55 ..." (dir = '<' or '>').
void log_trace(char dir, const uint8_t *data, uint16_t len);

// Raw output for TinyUSB debugging (CFG_TUSB_DEBUG_PRINTF): without a label and without a line break.
int log_raw_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// Hand over what has accumulated to UART, as much as fits, without waiting. Call from the main loop.
void log_flush(void);

// Byte received over UART (GP1) or Bluetooth (log_inject), or -1, without waiting.
int log_getc(void);

// The second log recipient is Bluetooth LE (Nordic UART service). Independent of UART: a slow client
// UART is not affected. When connecting, the client receives the last 4 KB of log.
void log_ble_attach(bool on);
uint16_t log_ble_read(uint8_t *out, uint16_t max);  // take the accumulated data for BLE
bool log_ble_pending(void);
void log_inject(const uint8_t *data, uint16_t len);  // console commands arriving over BLE

// quiet: suppress detailed TinyUSB debugging (log_raw_printf); own probe lines are always written.
void log_set_quiet(bool on);
bool log_get_quiet(void);

// How many bytes were lost due to buffer overflow.
uint32_t log_dropped(void);

#endif
