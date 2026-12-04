// Flash crash log (see crashlog.h). Record: header (16 bytes) + data, remainder of the sector 0xFF.
#include "crashlog.h"

#include <string.h>

#include "hardware/flash.h"
#include "hardware/sync.h"

#define CRASH_BASE (PICO_FLASH_SIZE_BYTES - 8 * FLASH_SECTOR_SIZE)
#define CRASH_MAGIC 0x48534152u  // 'RASH'

_Static_assert(sizeof(crashlog_hdr_t) + CRASHLOG_PAYLOAD_MAX <= FLASH_SECTOR_SIZE, "failure log entry = one sector");

static uint8_t sector[FLASH_SECTOR_SIZE];  // sector image in RAM (source for flash_range_program)

static uint32_t crc32(const uint8_t *p, uint32_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static const crashlog_hdr_t *slot_hdr(uint32_t slot) {
    const crashlog_hdr_t *h = (const crashlog_hdr_t *)(XIP_BASE + CRASH_BASE + slot * FLASH_SECTOR_SIZE);
    if (h->magic != CRASH_MAGIC || h->seq == 0 || h->len > CRASHLOG_PAYLOAD_MAX) return NULL;
    if (crc32((const uint8_t *)(h + 1), h->len) != h->crc) return NULL;
    return h;
}

const uint8_t *crashlog_payload(const crashlog_hdr_t *h) { return (const uint8_t *)(h + 1); }

uint32_t crashlog_list(uint32_t *seqs) {
    uint32_t n = 0;
    for (uint32_t s = 0; s < CRASHLOG_SLOTS; s++) {
        const crashlog_hdr_t *h = slot_hdr(s);
        if (h) seqs[n++] = h->seq;
    }
    for (uint32_t i = 1; i < n; i++)  // sort in ascending order (n ≤ 4)
        for (uint32_t j = i; j > 0 && seqs[j - 1] > seqs[j]; j--) {
            uint32_t t = seqs[j];
            seqs[j] = seqs[j - 1];
            seqs[j - 1] = t;
        }
    return n;
}

const crashlog_hdr_t *crashlog_find(uint32_t seq) {
    const crashlog_hdr_t *best = NULL;
    for (uint32_t s = 0; s < CRASHLOG_SLOTS; s++) {
        const crashlog_hdr_t *h = slot_hdr(s);
        if (!h) continue;
        if (seq ? h->seq == seq : (!best || h->seq > best->seq)) best = h;
    }
    return best;
}

bool crashlog_save(const void *payload, uint32_t len) {
    if (len > CRASHLOG_PAYLOAD_MAX) return false;
    // the next slot after the newest record; if there are no records, zero
    uint32_t slot = 0, seq = 1;
    for (uint32_t s = 0; s < CRASHLOG_SLOTS; s++) {
        const crashlog_hdr_t *h = slot_hdr(s);
        if (h && h->seq >= seq) {
            seq = h->seq + 1;
            slot = (s + 1) % CRASHLOG_SLOTS;
        }
    }
    memset(sector, 0xFF, sizeof sector);
    crashlog_hdr_t hdr = {CRASH_MAGIC, seq, len, crc32(payload, len)};
    memcpy(sector, &hdr, sizeof hdr);
    memcpy(sector + sizeof hdr, payload, len);
    uint32_t off = CRASH_BASE + slot * FLASH_SECTOR_SIZE;
    uint32_t irq = save_and_disable_interrupts();
    flash_range_erase(off, FLASH_SECTOR_SIZE);
    flash_range_program(off, sector, FLASH_SECTOR_SIZE);
    restore_interrupts(irq);
    return slot_hdr(slot) != NULL && slot_hdr(slot)->seq == seq;
}

void crashlog_clear(void) {
    memset(sector, 0xFF, sizeof sector);
    for (uint32_t s = 0; s < CRASHLOG_SLOTS; s++) {
        uint32_t off = CRASH_BASE + s * FLASH_SECTOR_SIZE;
        uint32_t irq = save_and_disable_interrupts();
        flash_range_erase(off, FLASH_SECTOR_SIZE);
        restore_interrupts(irq);
    }
}
