// AVRCP absolute volume arithmetic (IPICO-130, build 0.9): abs_volume.c. Host only.
// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/abs_volume.c firmware/probe/tests/test_abs_volume.c -o /tmp/test_abs_volume
#include <stdint.h>
#include <stdio.h>

#include "abs_volume.h"

static int failures;
#define CHECK(c, ...)                              \
    do {                                           \
        if (!(c)) {                                \
            failures++;                            \
            printf("FAIL %d: ", __LINE__);         \
            printf(__VA_ARGS__);                   \
            printf("\n");                          \
        }                                          \
    } while (0)

// Ends of the range: 0 % is 0, 100 % is the top value 127.
static void test_ends(void) {
    CHECK(abs_volume_from_percent(0) == 0, "0 %% -> 0, got %u", abs_volume_from_percent(0));
    CHECK(abs_volume_from_percent(100) == 127, "100 %% -> 127, got %u", abs_volume_from_percent(100));
}

// The target of build 0.9: 80 % is 101.6, rounded to 102.
static void test_target(void) {
    CHECK(ABS_VOLUME_TARGET_PERCENT == 80, "target constant is 80, got %d", ABS_VOLUME_TARGET_PERCENT);
    CHECK(abs_volume_from_percent(ABS_VOLUME_TARGET_PERCENT) == 102, "80 %% -> 102, got %u",
          abs_volume_from_percent(ABS_VOLUME_TARGET_PERCENT));
}

// Normal values in the middle of the range.
static void test_middle(void) {
    CHECK(abs_volume_from_percent(50) == 64, "50 %% -> 64 (63.5 rounds up), got %u", abs_volume_from_percent(50));
    CHECK(abs_volume_from_percent(10) == 13, "10 %% -> 13 (13.2), got %u", abs_volume_from_percent(10));
    CHECK(abs_volume_from_percent(20) == 25, "20 %% -> 25 (25.4), got %u", abs_volume_from_percent(20));
    CHECK(abs_volume_from_percent(99) == 126, "99 %% -> 126 (126.2), got %u", abs_volume_from_percent(99));
}

// Rounding to nearest: 1 % is 1.27 -> 1, 3 % is 3.81 -> 4.
static void test_rounding(void) {
    CHECK(abs_volume_from_percent(1) == 1, "1 %% -> 1, got %u", abs_volume_from_percent(1));
    CHECK(abs_volume_from_percent(3) == 4, "3 %% -> 4 (3.81), got %u", abs_volume_from_percent(3));
}

// Above 100 the value is clamped to 127; no value above 127 is ever returned.
static void test_clamp(void) {
    CHECK(abs_volume_from_percent(101) == 127, "101 %% clamps to 127, got %u", abs_volume_from_percent(101));
    CHECK(abs_volume_from_percent(1000) == 127, "1000 %% clamps to 127, got %u", abs_volume_from_percent(1000));
    CHECK(abs_volume_from_percent(UINT32_MAX) == 127, "UINT32_MAX clamps to 127, got %u",
          abs_volume_from_percent(UINT32_MAX));
}

// Over the whole percent range: never above 127, never decreasing.
static void test_monotonic(void) {
    uint8_t prev = 0;
    for (uint32_t p = 0; p <= 100; p++) {
        uint8_t v = abs_volume_from_percent(p);
        CHECK(v <= 127, "%lu %% gives %u (> 127)", (unsigned long)p, v);
        CHECK(v >= prev, "%lu %% gives %u, less than the previous %u", (unsigned long)p, v, prev);
        prev = v;
    }
}

int main(void) {
    test_ends();
    test_target();
    test_middle();
    test_rounding();
    test_clamp();
    test_monotonic();
    if (!failures) printf("OK: all abs volume tests passed\n");
    return failures ? 1 : 0;
}
