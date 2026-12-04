// Pico SDK hardware/sync.h stub for Mac tests (tests/test_crashlog.c).
// The fake_irq_off counter (defined in the test) indicates that the interrupts are off; the test checks the balance.
#ifndef STUB_HARDWARE_SYNC_H
#define STUB_HARDWARE_SYNC_H

#include <stdint.h>

extern unsigned fake_irq_off;  // defined in the test

static inline uint32_t save_and_disable_interrupts(void) {
    fake_irq_off++;
    return 0xA5u;
}

static inline void restore_interrupts(uint32_t status) {
    (void)status;
    fake_irq_off--;
}

#endif
