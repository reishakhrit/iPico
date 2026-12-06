// Makeup gain arithmetic (IPICO-130): gain.c, Q8 gains (256 = 1x, 1024 = 4x limit). Host only.
// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/gain.c firmware/probe/tests/test_gain.c -o /tmp/test_gain
#include <stdint.h>
#include <stdio.h>

#include "gain.h"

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

#define REF 800u  // the firmware passes MAKEUP_REF_PERMILLE (placeholder); the tests use 800 as an input

// No gain change: phone volume unknown, or at or above the reference.
static void test_makeup_unity(void) {
    CHECK(makeup_gain_q8(-1, REF) == GAIN_UNITY, "unknown volume -> 1x, got %u", makeup_gain_q8(-1, REF));
    CHECK(makeup_gain_q8(800, REF) == GAIN_UNITY, "800 = reference -> 1x, got %u", makeup_gain_q8(800, REF));
    CHECK(makeup_gain_q8(1000, REF) == GAIN_UNITY, "100 %% -> 1x, got %u", makeup_gain_q8(1000, REF));
    CHECK(makeup_gain_q8(900, REF) == GAIN_UNITY, "above reference -> 1x, got %u", makeup_gain_q8(900, REF));
}

// Below the reference: ref / phone, Q8, truncated.
static void test_makeup_ratio(void) {
    CHECK(makeup_gain_q8(400, REF) == 512, "400 of 800 -> 2x (512), got %u", makeup_gain_q8(400, REF));
    CHECK(makeup_gain_q8(250, REF) == 819, "250 of 800 -> 3.2x (819), got %u", makeup_gain_q8(250, REF));
    CHECK(makeup_gain_q8(500, 1000) == 512, "500 of 1000 -> 2x (512), got %u", makeup_gain_q8(500, 1000));
    CHECK(makeup_gain_q8(799, REF) == 256, "799 just below 800 truncates to 256, got %u", makeup_gain_q8(799, REF));
}

// Limit: volume 0 and very low volumes give the 4x cap (1024), never more.
static void test_makeup_limit(void) {
    CHECK(makeup_gain_q8(0, REF) == GAIN_MAX_Q8, "volume 0 -> 4x cap, got %u", makeup_gain_q8(0, REF));
    CHECK(makeup_gain_q8(1, REF) == GAIN_MAX_Q8, "volume 1 -> cap, got %u", makeup_gain_q8(1, REF));
    CHECK(makeup_gain_q8(100, REF) == GAIN_MAX_Q8, "volume 100 -> cap (8x before the limit), got %u",
          makeup_gain_q8(100, REF));
    CHECK(makeup_gain_q8(200, REF) == GAIN_MAX_Q8, "volume 200 -> cap (4x exactly), got %u", makeup_gain_q8(200, REF));
}

// User gain times makeup gain, Q8, truncated, capped at 4x.
static void test_combine(void) {
    CHECK(combine_gain_q8(GAIN_UNITY, GAIN_UNITY) == GAIN_UNITY, "1x * 1x = 1x, got %u",
          combine_gain_q8(GAIN_UNITY, GAIN_UNITY));
    CHECK(combine_gain_q8(256, 1024) == 1024, "user 100 %% * 4x = 4x, got %u", combine_gain_q8(256, 1024));
    CHECK(combine_gain_q8(128, 1024) == 512, "user 50 %% * 4x = 2x, got %u", combine_gain_q8(128, 1024));
    CHECK(combine_gain_q8(1024, 1024) == GAIN_MAX_Q8, "4x * 4x capped at 4x, got %u", combine_gain_q8(1024, 1024));
    CHECK(combine_gain_q8(256, 256) == 256, "1x * 1x stays 1x");
    CHECK(combine_gain_q8(0, 1024) == 0, "user mute (0) stays 0, got %u", combine_gain_q8(0, 1024));
    CHECK(combine_gain_q8(100, 256) == 100, "100 * 1x unchanged, got %u", combine_gain_q8(100, 256));
    CHECK(combine_gain_q8(300, 1024) == GAIN_MAX_Q8, "user 117 %% * 4x capped, got %u", combine_gain_q8(300, 1024));
}

// The chain the firmware uses: makeup from the phone volume, then combined with the user gain.
static void test_chain(void) {
    uint32_t g = combine_gain_q8(256, makeup_gain_q8(400, REF));
    CHECK(g == 512, "user 1x, phone 40 %%: 2x, got %u", g);
    g = combine_gain_q8(256, makeup_gain_q8(1000, REF));
    CHECK(g == 256, "user 1x, phone 100 %%: 1x, got %u", g);
}

int main(void) {
    test_makeup_unity();
    test_makeup_ratio();
    test_makeup_limit();
    test_combine();
    test_chain();
    if (!failures) printf("OK: all gain tests passed\n");
    return failures ? 1 : 0;
}
