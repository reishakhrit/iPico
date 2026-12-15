// Save the startup script to the last sector of the Pico 2 W flash.
// During erase or write interrupts are disabled (~50 ms): USB may go silent for that time,
// Boot save is best done not in the middle of an exchange with the machine.
#include <string.h>

#include "bootcfg.h"
#include "hardware/flash.h"
#include "hardware/sync.h"

// On RP2350 the last sector is lost when flashing UF2 (that is how it was), and there are two sectors before it
// It occupies the Bluetooth key storage (PICO_FLASH_BANK_STORAGE_OFFSET). The script is even earlier.
#define BOOT_FLASH_OFFSET (PICO_FLASH_SIZE_BYTES - 4 * FLASH_SECTOR_SIZE)

_Static_assert(BOOT_BLOCK_SIZE == FLASH_SECTOR_SIZE, "script block = one flash sector");

static uint8_t block[BOOT_BLOCK_SIZE];

bool bootcfg_flash_load(bootcfg_t *c) {
    return bootcfg_unpack((const uint8_t *)(XIP_BASE + BOOT_FLASH_OFFSET), BOOT_BLOCK_SIZE, c);
}

static void write_block(void) {
    uint32_t irq = save_and_disable_interrupts();
    flash_range_erase(BOOT_FLASH_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(BOOT_FLASH_OFFSET, block, BOOT_BLOCK_SIZE);
    restore_interrupts(irq);
}

bool bootcfg_flash_save(const bootcfg_t *c) {
    memset(block, 0xFF, sizeof(block));
    if (!bootcfg_pack(c, block, sizeof(block))) return false;
    write_block();
    bootcfg_t check;
    return bootcfg_flash_load(&check) && check.n == c->n;
}

void bootcfg_flash_erase(void) {
    memset(block, 0xFF, sizeof(block));
    write_block();
}
