// Pico SDK pico/time.h stub for Mac tests (tests/test_log.c): the clock is a variable the test sets.
#ifndef STUB_PICO_TIME_H
#define STUB_PICO_TIME_H

#include <stdint.h>

extern uint64_t fake_now_us;  // defined in the test

static inline uint64_t time_us_64(void) { return fake_now_us; }

#endif
