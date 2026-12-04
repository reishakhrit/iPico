// Pico SDK hardware/flash.h stub for Mac tests (tests/test_crashlog.c).
// "Flash" is the fake_flash array in RAM (defined in the test); XIP-address = its address. Erase sets 0xFF,
// write is bitwise and (as NOR: without erasing, bits can only be reset). Alignment violation
// from the SDK (sector erase, page write) is computed and checked by the test.
#ifndef STUB_HARDWARE_FLASH_H
#define STUB_HARDWARE_FLASH_H

#include <stddef.h>
#include <stdint.h>

#define PICO_FLASH_SIZE_BYTES (4u * 1024u * 1024u)
#define FLASH_SECTOR_SIZE 4096u
#define FLASH_PAGE_SIZE 256u

extern uint8_t fake_flash[PICO_FLASH_SIZE_BYTES];  // defined in the test
extern unsigned fake_flash_bad_calls;              // Calls with misaligned access or boundaries
#define XIP_BASE ((uintptr_t)fake_flash)

static inline void flash_range_erase(uint32_t offs, size_t count) {
    if (offs % FLASH_SECTOR_SIZE || count % FLASH_SECTOR_SIZE || (size_t)offs + count > PICO_FLASH_SIZE_BYTES) {
        fake_flash_bad_calls++;
        return;
    }
    for (size_t i = 0; i < count; i++) fake_flash[offs + i] = 0xFF;
}

static inline void flash_range_program(uint32_t offs, const uint8_t *data, size_t count) {
    if (offs % FLASH_PAGE_SIZE || count % FLASH_PAGE_SIZE || (size_t)offs + count > PICO_FLASH_SIZE_BYTES) {
        fake_flash_bad_calls++;
        return;
    }
    for (size_t i = 0; i < count; i++) fake_flash[offs + i] &= data[i];  // NOR: bits are only reset
}

#endif
