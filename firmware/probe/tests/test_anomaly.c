// Buffer anomaly decision (IPICO-125): anomaly.c, a pure function with fake time. Host only.
// The caller feeds the cumulative underrun and overrun counters of the audio ring; anomaly_step says whether to print a
// line now. The first anomaly after a quiet period (30 s) prints at once; otherwise at most one line per 10 s, and the
// held-back anomalies are reported at the next line time with their count. A counter going down (ring reset by
// "pat off") takes the new value as the change. The line text (MARK AUDIO buffer anomaly ...) is built by the caller.
// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/anomaly.c firmware/probe/loglevel.c firmware/probe/tests/test_anomaly.c -o /tmp/test_anomaly
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "anomaly.h"
#include "loglevel.h"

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

static bool step(anomaly_t *a, uint32_t under, uint32_t over, uint32_t now, anomaly_out_t *out) {
    return anomaly_step(a, under, over, now, out);
}

static void test_first_call_does_not_print(void) {
    anomaly_t a;
    anomaly_out_t o;
    anomaly_init(&a);
    CHECK(!step(&a, 0, 0, 1000, &o), "first call with zero counters: no print");
    anomaly_init(&a);
    CHECK(!step(&a, 7, 3, 1000, &o), "first call with counters already non-zero: only recorded, no print");
}

static void test_quiet_start_prints_nothing(void) {
    anomaly_t a;
    anomaly_out_t o;
    anomaly_init(&a);
    step(&a, 0, 0, 1000, &o);
    CHECK(!step(&a, 0, 0, 5000, &o), "quiet 4 s: no print");
    CHECK(!step(&a, 0, 0, 60000, &o), "quiet a minute: no print");
    CHECK(!o.print, "nothing to print");
}

static void test_first_event_prints_at_once(void) {
    anomaly_t a;
    anomaly_out_t o;
    anomaly_init(&a);
    step(&a, 0, 0, 1000, &o);
    CHECK(step(&a, 1, 0, 2000, &o), "first underrun prints at once");
    CHECK(o.under == 1 && o.over == 0 && o.suppressed == 0,
          "the line counts 1 underrun, 0 overruns, nothing held back, got %lu/%lu/%lu",
          (unsigned long)o.under, (unsigned long)o.over, (unsigned long)o.suppressed);
}

static void test_events_inside_10s_are_held_and_flushed_with_the_count(void) {
    anomaly_t a;
    anomaly_out_t o;
    anomaly_init(&a);
    step(&a, 0, 0, 1000, &o);
    CHECK(step(&a, 1, 0, 2000, &o), "first event prints");
    CHECK(!step(&a, 2, 0, 4000, &o), "second event 2 s later: held, no print");
    CHECK(!step(&a, 3, 0, 6000, &o), "third event 4 s later: held, no print");
    CHECK(!step(&a, 3, 0, 9000, &o), "no event, 7 s after the last line: still held");
    CHECK(step(&a, 3, 0, 12000, &o), "no event, 10 s after the last line: the held ones are reported");
    CHECK(o.under == 2 && o.suppressed == 2,
          "the line reports the two held underruns (total since the last line 2, held back 2), got %lu/%lu",
          (unsigned long)o.under, (unsigned long)o.suppressed);
}

static void test_held_event_in_the_same_step_is_not_counted_as_held(void) {
    anomaly_t a;
    anomaly_out_t o;
    anomaly_init(&a);
    step(&a, 0, 0, 1000, &o);
    step(&a, 1, 0, 2000, &o);                       // printed
    CHECK(!step(&a, 2, 0, 4000, &o), "held");
    CHECK(step(&a, 3, 0, 12000, &o), "the 10 s point brings a new event and the held one: one line");
    CHECK(o.under == 2, "both underruns in the line, got %lu", (unsigned long)o.under);
    CHECK(o.suppressed == 1, "held back is the earlier one, not the one of this step, got %lu",
          (unsigned long)o.suppressed);
}

static void test_quiet_30s_then_prints_at_once(void) {
    anomaly_t a;
    anomaly_out_t o;
    anomaly_init(&a);
    step(&a, 0, 0, 1000, &o);
    CHECK(step(&a, 1, 0, 2000, &o), "event prints");
    CHECK(step(&a, 2, 0, 40000, &o), "an event 38 s after the last one (quiet 30 s): prints at once");
    CHECK(o.suppressed == 0, "nothing held back after a quiet period, got %lu", (unsigned long)o.suppressed);
}

static void test_counter_reset_takes_the_new_value(void) {
    // "pat off" clears the ring counters: 500 -> 0 is a change of 0; then 0 -> 2 is a change of 2 (no wrap)
    anomaly_t a;
    anomaly_out_t o;
    anomaly_init(&a);
    step(&a, 500, 0, 1000, &o);                    // recorded
    CHECK(!step(&a, 0, 0, 2000, &o), "reset 500 -> 0: no anomaly, no print");
    CHECK(step(&a, 2, 0, 40000, &o), "0 -> 2 after the reset: an anomaly of 2 (quiet, so it prints)");
    CHECK(o.under == 2, "the change after the reset is 2, not a wrapped number, got %lu", (unsigned long)o.under);
}

static void test_overrun_and_underrun_together(void) {
    anomaly_t a;
    anomaly_out_t o;
    anomaly_init(&a);
    step(&a, 0, 0, 1000, &o);
    CHECK(step(&a, 1, 2, 2000, &o), "one underrun and two overruns in one step: one line");
    CHECK(o.under == 1 && o.over == 2 && o.suppressed == 0,
          "the line has 1 underrun and 2 overruns, got %lu/%lu/%lu", (unsigned long)o.under,
          (unsigned long)o.over, (unsigned long)o.suppressed);
}

static void test_overrun_alone_prints(void) {
    anomaly_t a;
    anomaly_out_t o;
    anomaly_init(&a);
    step(&a, 0, 0, 1000, &o);
    CHECK(step(&a, 0, 1, 2000, &o), "first overrun prints at once");
    CHECK(o.over == 1 && o.under == 0, "overrun line counts 1 overrun");
}

static void test_line_is_level_1(void) {
    // the caller's text starts "MARK AUDIO buffer anomaly" (an event, level 1)
    const char *line = "MARK AUDIO buffer anomaly: underruns=1 overruns=0 since the last line, held back=0";
    CHECK(loglevel_of(line) == 1, "the anomaly line is level 1, got %u", loglevel_of(line));
    loglevel_set(0);
    CHECK(!loglevel_pass(line), "at level 0 the anomaly line is not shown");
    loglevel_set(1);
    CHECK(loglevel_pass(line), "at level 1 the anomaly line is shown");
    loglevel_set(0);
}

int main(void) {
    test_first_call_does_not_print();
    test_quiet_start_prints_nothing();
    test_first_event_prints_at_once();
    test_events_inside_10s_are_held_and_flushed_with_the_count();
    test_held_event_in_the_same_step_is_not_counted_as_held();
    test_quiet_30s_then_prints_at_once();
    test_counter_reset_takes_the_new_value();
    test_overrun_and_underrun_together();
    test_overrun_alone_prints();
    test_line_is_level_1();
    if (!failures) printf("OK: all anomaly tests passed\n");
    return failures ? 1 : 0;
}
