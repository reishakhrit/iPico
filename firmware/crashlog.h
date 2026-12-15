#ifndef CRASHLOG_H
#define CRASHLOG_H
// Failure log in flash: ring of 4 sectors (4096 bytes each, one record per sector).
// Written only after a failure (at boot, from rec_init); during normal operation the flash is not touched.
// Location: sectors from −8 to −5 counted from the end of flash (the last sector is lost when UF2 is flashed,
// The two in front of it are Bluetooth keys, the fourth from the end is the launch scenario, see bootcfg_flash.c.
#include <stdbool.h>
#include <stdint.h>

#define CRASHLOG_SLOTS 4u
#define CRASHLOG_PAYLOAD_MAX 4016u  // sector 4096 − header 16 − reserve 64 bytes: the record takes almost the whole sector

typedef struct {
    uint32_t magic;
    uint32_t seq;  // serial number of the record (increases), 0 never happens
    uint32_t len;  // data byte after the header
    uint32_t crc;  // CRC32 of data
} crashlog_hdr_t;

// Append the record to the next ring sector. Interrupts are disabled during erase or write (~50 ms).
bool crashlog_save(const void *payload, uint32_t len);
// Record with number seq (0 is the newest); the data lies in flash (address in XIP), NULL if absent or damaged.
const crashlog_hdr_t *crashlog_find(uint32_t seq);
// Recording data (immediately after the header).
const uint8_t *crashlog_payload(const crashlog_hdr_t *h);
// How many valid records there are and their numbers (ascending) in seqs[CRASHLOG_SLOTS].
uint32_t crashlog_list(uint32_t *seqs);
void crashlog_clear(void);

#endif
