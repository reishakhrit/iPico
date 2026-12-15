// Pico SDK hardware/gpio.h stub for Mac tests (tests/test_log.c): the calls do nothing.
#ifndef STUB_HARDWARE_GPIO_H
#define STUB_HARDWARE_GPIO_H

typedef enum { GPIO_FUNC_UART = 2 } gpio_function_t;

static inline void gpio_set_function(unsigned pin, gpio_function_t f) {
    (void)pin;
    (void)f;
}

static inline void gpio_pull_up(unsigned pin) { (void)pin; }

#endif
