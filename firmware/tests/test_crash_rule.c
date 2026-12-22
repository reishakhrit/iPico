// Tests of the crash log rules (IPICO-207):
// cc -std=c11 -Wall -Wextra -I firmware firmware/crash_rule.c firmware/tests/test_crash_rule.c -o /tmp/t && /tmp/t
#include <stdio.h>
#include <string.h>

#include "crash_rule.h"

static int failures;
#define CHECK(c, ...)                         \
    do {                                      \
        if (!(c)) {                           \
            failures++;                       \
            printf("FAIL %d: ", __LINE__);    \
            printf(__VA_ARGS__);              \
            printf("\n");                     \
        }                                     \
    } while (0)

#define HANG(up, pc_, lr_) (&(crash_id_t){.uptime_ms = (up), .pc = (pc_), .lr = (lr_)})
#define FAULT(up, fpc, flr) (&(crash_id_t){.fault = 1, .f_pc = (fpc), .f_lr = (flr), .uptime_ms = (up)})

#define PC 0x10004000u
#define LR 0x10008001u

// The flash log as the rule sees it: the records that were written, newest last.
static crash_id_t flash[16];
static unsigned written;

static bool boot(const crash_id_t *cur) {
    bool skip = crash_rule_skip(cur, written ? &flash[written - 1] : NULL, written > 1 ? &flash[written - 2] : NULL);
    if (!skip) flash[written++] = *cur;
    return !skip;
}

static void same_hang(void) {
    const crash_id_t *a = HANG(3000, PC, LR);
    CHECK(!crash_rule_skip(a, NULL, NULL), "empty log: the record must be written");
    CHECK(crash_rule_skip(HANG(3000, PC, LR), a, NULL), "same PC and LR: not written");
    CHECK(crash_rule_skip(HANG(9000, PC, LR), a, NULL), "uptime does not identify an early failure");
    CHECK(crash_rule_skip(HANG(3000, PC + 255, LR), a, NULL), "PC +255: same failure");
    CHECK(crash_rule_skip(HANG(3000, PC - 255, LR), a, NULL), "PC -255: same failure");
    CHECK(!crash_rule_skip(HANG(3000, PC + 256, LR), a, NULL), "PC +256: another failure");
    CHECK(!crash_rule_skip(HANG(3000, PC - 256, LR), a, NULL), "PC -256: another failure");
    CHECK(!crash_rule_skip(HANG(3000, PC, LR + 2), a, NULL), "another LR: another failure");
    CHECK(!crash_rule_skip(HANG(3000, 0xFFFFFFF0u, LR), HANG(3000, 0x10u, LR), NULL), "PC distance does not wrap around");
    // no samples: PC and LR are 0, two such records are the same failure
    CHECK(crash_rule_skip(HANG(3000, 0, 0), HANG(3000, 0, 0), NULL), "no samples twice: same failure");
}

static void late_hang(void) {
    const crash_id_t *a = HANG(3000, PC, LR);
    CHECK(!crash_rule_skip(HANG(20000, PC, LR), a, a), "uptime 20000 ms is not early: written");
    CHECK(!crash_rule_skip(HANG(3600000, PC, LR), a, a), "late hang: always written");
    CHECK(crash_rule_skip(HANG(19999, PC, LR), a, NULL), "uptime 19999 ms is early");
    CHECK(crash_rule_skip(HANG(3000, PC, LR), HANG(60000, PC, LR), NULL), "same PC and LR as a late record: not written");
}

static void cap(void) {
    const crash_id_t *cur = HANG(3000, PC + 0x3000, LR + 0x3000);  // differs from every record below
    const crash_id_t *e1 = HANG(3000, PC, LR), *e2 = HANG(19999, PC + 0x1000, LR);
    const crash_id_t *late = HANG(20000, PC, LR), *fault = FAULT(3000, PC, LR);
    CHECK(crash_rule_skip(cur, e1, e2), "two early records without a fault: the third is not written");
    CHECK(!crash_rule_skip(cur, e1, NULL), "one early record: written");
    CHECK(!crash_rule_skip(cur, late, e1), "the newest is late: written");
    CHECK(!crash_rule_skip(cur, e1, late), "the older is late: written");
    CHECK(!crash_rule_skip(cur, fault, e1), "the newest has a fault: written");
    CHECK(!crash_rule_skip(cur, e1, fault), "the older has a fault: written");
    CHECK(!crash_rule_skip(HANG(20000, PC, LR), e1, e2), "the cap does not apply to a late record");
    CHECK(!crash_rule_skip(FAULT(3000, PC, LR), e1, e2), "the cap does not apply to a hardware fault");
}

// The two skips have their own log lines, so the verdict must be the right one.
static void verdicts(void) {
    const crash_id_t *e1 = HANG(3000, PC, LR), *e2 = HANG(3000, PC + 0x1000, LR);
    const crash_id_t *late = HANG(60000, PC, LR), *f = FAULT(3000, PC, LR);
    CHECK(crash_rule_skip(e1, NULL, NULL) == CRASH_WRITE, "empty log: CRASH_WRITE");
    CHECK(crash_rule_skip(e2, e1, NULL) == CRASH_WRITE, "another early hang: CRASH_WRITE");
    CHECK(crash_rule_skip(e1, e1, NULL) == CRASH_SKIP_SAME, "same hang, one record: CRASH_SKIP_SAME");
    CHECK(crash_rule_skip(e1, e1, late) == CRASH_SKIP_SAME, "same hang, the older is late: CRASH_SKIP_SAME");
    CHECK(crash_rule_skip(f, f, NULL) == CRASH_SKIP_SAME, "same fault: CRASH_SKIP_SAME");
    CHECK(crash_rule_skip(f, f, f) == CRASH_SKIP_SAME, "same fault after two: CRASH_SKIP_SAME");
    CHECK(crash_rule_skip(HANG(3000, PC + 0x2000, LR), e2, e1) == CRASH_SKIP_EARLY, "cap: CRASH_SKIP_EARLY");
    CHECK(crash_rule_skip(e2, e2, e1) == CRASH_SKIP_EARLY, "cap and same failure: CRASH_SKIP_EARLY");
}

static void faults(void) {
    const crash_id_t *f = FAULT(3000, PC, LR);
    CHECK(crash_rule_skip(FAULT(3000, PC, LR), f, NULL), "same fault: not written");
    CHECK(!crash_rule_skip(FAULT(3000, PC + 4, LR), f, NULL), "faults are compared exactly, not within 256 bytes");
    CHECK(!crash_rule_skip(FAULT(3000, PC, LR + 2), f, NULL), "another fault LR: written");
    CHECK(!crash_rule_skip(FAULT(20000, PC, LR), f, NULL), "late fault: written");
    CHECK(!crash_rule_skip(FAULT(3000, PC, LR), HANG(3000, PC, LR), NULL), "a fault after a hang: written");
    CHECK(!crash_rule_skip(HANG(3000, 0, 0), FAULT(3000, 0, 0), NULL), "a hang after a fault: written");
    CHECK(!crash_rule_skip(FAULT(3000, PC + 4, LR), f, f), "two early faults do not cap a third fault");
    crash_id_t a = *f, b = *f;
    a.pc = PC;
    b.pc = PC + 0x1000;
    CHECK(crash_rule_skip(&b, &a, NULL), "samples do not identify a hardware fault");
}

// The sequences of the task, boot after boot.
static void sequences(void) {
    written = 0;
    CHECK(boot(HANG(3000, PC, LR)), "first early hang: written");
    CHECK(boot(HANG(3000, PC + 0x1000, LR)), "second early hang, other PC: written");
    CHECK(!boot(HANG(3000, PC + 0x2000, LR + 0x40)), "third early hang: not written");
    CHECK(boot(HANG(60000, PC, LR)), "a late hang after them: written");
    CHECK(boot(HANG(3000, PC + 0x2000, LR)), "an early hang after a late record: written");

    written = 0;
    CHECK(boot(HANG(3000, PC, LR)), "first early hang: written");
    CHECK(!boot(HANG(3000, PC + 100, LR)), "the same hang again: not written");
    CHECK(written == 1, "records in flash: %u", written);
}

static void samples(void) {
    uint32_t ring[CRASH_SAMPLES];
    for (uint32_t i = 0; i < CRASH_SAMPLES; i++) ring[i] = 0xA0 + i;
    char b[260];

    strcpy(b, "x");
    CHECK(crash_rule_samples(b, sizeof b, ring, 0) == 0 && b[0] == 0, "no samples: 0 and an empty string, got \"%s\"", b);
    CHECK(crash_rule_samples(b, sizeof b, ring, 3) == 3 && !strcmp(b, "A0 A1 A2 "), "3 samples: \"%s\"", b);
    CHECK(crash_rule_samples(b, sizeof b, ring, 8) == 8 && !strcmp(b, "A0 A1 A2 A3 A4 A5 A6 A7 "), "8 samples: \"%s\"", b);
    CHECK(crash_rule_samples(b, sizeof b, ring, 12) == 8 && !strcmp(b, "A4 A5 A6 A7 A8 A9 AA AB "), "the last 8 of 12: \"%s\"", b);
    // 35 samples: the ring has wrapped, the newest one is at index 2
    CHECK(crash_rule_samples(b, sizeof b, ring, 35) == 8 && !strcmp(b, "AB AC AD AE AF A0 A1 A2 "), "wrapped ring: \"%s\"", b);

    for (uint32_t i = 0; i < CRASH_SAMPLES; i++) ring[i] = 0xFFFFFFFFu;
    char small[16];  // too small: truncated, terminated, no write past the end (ASan)
    crash_rule_samples(small, sizeof small, ring, 16);
    CHECK(memchr(small, 0, sizeof small) != NULL, "small buffer: the string must be terminated");
}

int main(void) {
    same_hang();
    late_hang();
    cap();
    faults();
    verdicts();
    sequences();
    samples();
    printf(failures ? "crash_rule: %d FAILED\n" : "crash_rule: all passed\n", failures);
    return failures != 0;
}
