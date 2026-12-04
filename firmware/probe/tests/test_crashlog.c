// Crash log tests (crashlog.c) with flash and interrupt stubs from tests/stubs:
// cc -std=c11 -Wall -Wextra -I firmware/probe -I firmware/probe/tests/stubs firmware/probe/crashlog.c \
//    firmware/probe/tests/test_crashlog.c -o /tmp/test_crashlog && /tmp/test_crashlog
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "crashlog.h"
#include "hardware/flash.h"  // stub: fake_flash, XIP_BASE, erase and write per NOR semantics

static int failures;
#define CHECK(c, ...)                                                       \
    do {                                                                    \
        if (!(c)) {                                                         \
            failures++;                                                     \
            printf("FAIL %d: ", __LINE__);                                  \
            printf(__VA_ARGS__);                                            \
            printf("\n");                                                   \
        }                                                                   \
    } while (0)

// "Flash" in RAM and stub counters (declared extern in tests/stubs/hardware/*.h)
uint8_t fake_flash[PICO_FLASH_SIZE_BYTES];
unsigned fake_flash_bad_calls;
unsigned fake_irq_off;

static uint8_t pay_a[100], pay_b[50], pay_max[CRASHLOG_PAYLOAD_MAX + 1];

static void fill(uint8_t *p, size_t n, uint8_t seed) {
    for (size_t i = 0; i < n; i++) p[i] = (uint8_t)(seed + i * 7);
}

// How many bytes of flash differ from the erased state (0xFF); first/last are their bounds
static size_t programmed(size_t *first, size_t *last) {
    size_t n = 0;
    *first = *last = 0;
    for (size_t i = 0; i < sizeof fake_flash; i++) {
        if (fake_flash[i] == 0xFF) continue;
        if (!n) *first = i;
        *last = i;
        n++;
    }
    return n;
}

int main(void) {
    memset(fake_flash, 0xFF, sizeof fake_flash);
    uint32_t seqs[CRASHLOG_SLOTS];
    size_t first, last;

    CHECK(crashlog_list(seqs) == 0 && crashlog_find(0) == NULL, "empty log: there must be no records");

    // 1. write and read
    fill(pay_a, 100, 1);
    CHECK(crashlog_save(pay_a, 100), "save(100 bytes) must return true");
    const crashlog_hdr_t *h = crashlog_find(0);
    CHECK(h != NULL && h->seq == 1 && h->len == 100, "first record: seq %lu",
          h ? (unsigned long)h->seq : 0ul);
    CHECK(h != NULL && memcmp(crashlog_payload(h), pay_a, 100) == 0, "The contents of the first record matched");
    CHECK(crashlog_find(1) == h, "find(1) - the same record");

    // 2. seq increases
    fill(pay_b, 50, 9);
    CHECK(crashlog_save(pay_b, 50), "save(50 bytes) must return true");
    h = crashlog_find(0);
    CHECK(h != NULL && h->seq == 2 && memcmp(crashlog_payload(h), pay_b, 50) == 0,
          "second record: seq 2, data matched");
    uint32_t n = crashlog_list(seqs);
    CHECK(n == 2 && seqs[0] == 1 && seqs[1] == 2, "list after two records: n=%lu", (unsigned long)n);

    // 3. ring buffer of the 4 sectors: after 5 records, the oldest (seq 1) is replaced
    for (uint8_t i = 0; i < 3; i++) {
        fill(pay_a, 100, (uint8_t)(10 + i));
        CHECK(crashlog_save(pay_a, 100), "save #%u", (unsigned)(3 + i));
    }
    n = crashlog_list(seqs);
    CHECK(n == CRASHLOG_SLOTS && seqs[0] == 2 && seqs[1] == 3 && seqs[2] == 4 && seqs[3] == 5,
          "ring: list n=%lu (waiting for 4: 2,3,4,5)", (unsigned long)n);
    CHECK(crashlog_find(1) == NULL, "ring buffer: seq 1 replaced, find(1) == NULL");
    h = crashlog_find(0);
    CHECK(h != NULL && h->seq == 5 && memcmp(crashlog_payload(h), pay_a, 100) == 0,
          "ring buffer: find(0) is the newest seq 5 with its data.");

    // 4. corrupted record is not accepted: corrupt one byte of data of seq 5 in flash
    uint8_t *rec = (uint8_t *)crashlog_find(0);
    CHECK(rec != NULL, "before damage, seq 5 record must be present");
    if (rec) rec[sizeof(crashlog_hdr_t) + 3] ^= 0x01;
    CHECK(crashlog_find(5) == NULL, "damaged seq 5: find(5) == NULL");
    CHECK(crashlog_find(0) != NULL && crashlog_find(0)->seq == 4, "after corruption, find(0) gives the next newest: seq 4");
    n = crashlog_list(seqs);
    CHECK(n == 3 && seqs[0] == 2 && seqs[1] == 3 && seqs[2] == 4, "list without the damaged one: n=%lu (waiting for 2,3,4)",
          (unsigned long)n);

    // 5. length: above maximum — rejected without changes; exactly maximum — recorded
    CHECK(!crashlog_save(pay_max, CRASHLOG_PAYLOAD_MAX + 1), "len > CRASHLOG_PAYLOAD_MAX — save returns false");
    CHECK(crashlog_list(seqs) == 3, "After the rejection, the log did not change.");
    fill(pay_max, CRASHLOG_PAYLOAD_MAX, 33);
    CHECK(crashlog_save(pay_max, CRASHLOG_PAYLOAD_MAX), "len == CRASHLOG_PAYLOAD_MAX — save returns true");
    // after corruption, the largest valid seq 4; the new record gets seq 5 and takes the corrupted slot
    h = crashlog_find(0);
    CHECK(h != NULL && h->seq == 5 && h->len == CRASHLOG_PAYLOAD_MAX &&
              memcmp(crashlog_payload(h), pay_max, CRASHLOG_PAYLOAD_MAX) == 0,
          "maximum-size record: seq 5, data matched");
    CHECK(crashlog_list(seqs) == 4 && seqs[3] == 5, "after the maximum record, the ring has 2,3,4,5");

    // 6. erase: the log is empty, the whole flash is 0xFF again
    CHECK(programmed(&first, &last) > 0, "before erasing the flash contains records");
    crashlog_clear();
    CHECK(crashlog_list(seqs) == 0 && crashlog_find(0) == NULL, "clear: the log is empty");
    CHECK(programmed(&first, &last) == 0, "clear: everything is erased (differing byte: %lu)", (unsigned long)programmed(&first, &last));

    // 7. one record occupies one sector and does not touch its neighbors; seq starts again from 1
    fill(pay_b, 50, 77);
    CHECK(crashlog_save(pay_b, 50), "save after clear");
    h = crashlog_find(0);
    CHECK(h != NULL && h->seq == 1, "After clear, the new record gets seq 1");
    size_t count = programmed(&first, &last);
    CHECK(count > 0 && first / FLASH_SECTOR_SIZE == last / FLASH_SECTOR_SIZE, "record in one sector: byte %lu, from %lu to %lu",
          (unsigned long)count, (unsigned long)first, (unsigned long)last);
    CHECK(count > 0 && first % FLASH_SECTOR_SIZE == 0, "The record starts at the sector boundary (offset %lu)",
          (unsigned long)first);
    CHECK(h != NULL && (size_t)((const uint8_t *)h - fake_flash) == first, "header — at the start of the record sector");

    // service: all operations were aligned, interrupts were disabled and enabled in pairs
    CHECK(fake_flash_bad_calls == 0, "Flash calls with misaligned access: %u", fake_flash_bad_calls);
    CHECK(fake_irq_off == 0, "interrupts: save/restore balance %u", fake_irq_off);

    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("test_crashlog: all passed\n");
    return 0;
}
