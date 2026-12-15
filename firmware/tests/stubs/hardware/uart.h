// Pico SDK hardware/uart.h stub for Mac tests (tests/test_log.c). The UART is a fake: the test defines the state.
#ifndef STUB_HARDWARE_UART_H
#define STUB_HARDWARE_UART_H

#include <stdbool.h>
#include <stdint.h>

typedef struct uart_inst uart_inst_t;
#define uart0 ((uart_inst_t *)0x1)

extern bool fake_uart_writable;   // the test sets it: may the transmitter take a byte now
extern unsigned fake_uart_rx_n;   // bytes waiting to be read by uart_getc
extern uint8_t fake_uart_rx[64];
extern void fake_uart_sent(uint8_t c);  // defined in the test: collects what the box sends to the UART

static inline void uart_init(uart_inst_t *u, unsigned baud) {
    (void)u;
    (void)baud;
}

static inline void uart_putc_raw(uart_inst_t *u, uint8_t c) {
    (void)u;
    fake_uart_sent(c);
}

static inline bool uart_is_writable(uart_inst_t *u) {
    (void)u;
    return fake_uart_writable;
}

static inline bool uart_is_readable(uart_inst_t *u) {
    (void)u;
    return fake_uart_rx_n > 0;
}

static inline uint8_t uart_getc(uart_inst_t *u) {
    (void)u;
    uint8_t c = fake_uart_rx[0];
    for (unsigned i = 1; i < fake_uart_rx_n; i++) fake_uart_rx[i - 1] = fake_uart_rx[i];
    fake_uart_rx_n--;
    return c;
}

#endif
