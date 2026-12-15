// Start script: console commands saved in flash and executed at power-on
// (before USB starts). So Pico “remembers” the mode, rules and settings after turning off the ignition.
// Packing and unpacking do not depend on hardware (tests/test_rules.c); flash writes — bootcfg_flash_*.
#ifndef BOOTCFG_H
#define BOOTCFG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BOOT_LINES_MAX 24
#define BOOT_LINE_MAX 160
#define BOOT_BLOCK_SIZE 4096  // flash sector

typedef struct {
    int n;
    char line[BOOT_LINES_MAX][BOOT_LINE_MAX + 1];
} bootcfg_t;

// Add a line (without “\n”); false — no space, or the line is too long or empty.
bool bootcfg_add(bootcfg_t *c, const char *text);
bool bootcfg_del(bootcfg_t *c, int index);

// Block: “PRB1”, number of lines (2 bytes), data length (2), data CRC-32 (4), lines separated by “\n”.
// Returns the block length, or 0 if there is not enough space.
size_t bootcfg_pack(const bootcfg_t *c, uint8_t *buf, size_t size);
// false — no block (blank flash), foreign data or wrong sum.
bool bootcfg_unpack(const uint8_t *buf, size_t size, bootcfg_t *c);

uint32_t bootcfg_crc32(const uint8_t *d, size_t n);

// Only on Pico: the latest sector of flash.
bool bootcfg_flash_load(bootcfg_t *c);
bool bootcfg_flash_save(const bootcfg_t *c);
void bootcfg_flash_erase(void);

#endif
