// Buffer anomaly line (IPICO-125): anomaly.c, a pure function with fake time. Host only.
// The caller passes the cumulative underrun and overrun totals of the audio ring and the time. A line is printed for an
// event when no line was printed in the last 10 s; otherwise the event is held back and reported with the next printed
// line. The text: "MARK AUDIO anomaly: underrun x2, overrun x1 (total underrun 17, overrun 3, suppressed 4)".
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

#define CAP 128

static bool check(anomaly_t *a, uint32_t now, uint32_t under, uint32_t over, char *text) {
    text[0] = 0;
    return anomaly_check(a, now, under, over, text, CAP);
}

static void test_first_call_does_not_print(void) {
    anomaly_t a;
    char t[CAP];
    anomaly_init(&a);
    CHECK(!check(&a, 1000, 0, 0, t), "first call with zero totals: no print");
    anomaly_init(&a);
    CHECK(!check(&a, 1000, 7, 3, t), "first call with totals already non-zero: only recorded");
    CHECK(t[0] == 0, "no text from the first call");
}

static void test_quiet_start_prints_nothing(void) {
    anomaly_t a;
    char t[CAP];
    anomaly_init(&a);
    check(&a, 1000, 0, 0, t);
    CHECK(!check(&a, 5000, 0, 0, t), "quiet 4 s: no print");
    CHECK(!check(&a, 60000, 0, 0, t), "quiet a minute: no print");
}

static void test_first_event_prints_at_once(void) {
    anomaly_t a;
    char t[CAP];
    anomaly_init(&a);
    check(&a, 1000, 0, 0, t);
    CHECK(check(&a, 2000, 1, 0, t), "first underrun prints at once");
    CHECK(strcmp(t, "MARK AUDIO anomaly: underrun x1 (total underrun 1, overrun 0)") == 0,
          "first underrun text, got \"%s\"", t);
}

static void test_events_within_10s_are_held_and_reported_with_the_next_line(void) {
    anomaly_t a;
    char t[CAP];
    anomaly_init(&a);
    check(&a, 1000, 0, 0, t);
    CHECK(check(&a, 2000, 1, 0, t), "first event printed");
    CHECK(!check(&a, 4000, 2, 0, t), "second event 2 s later: held");
    CHECK(!check(&a, 6000, 3, 0, t), "third event 4 s later: held");
    CHECK(check(&a, 12100, 4, 0, t), "an event 10.1 s after the printed line: prints");
    CHECK(strcmp(t, "MARK AUDIO anomaly: underrun x3 (total underrun 4, overrun 0, suppressed 2)") == 0,
          "the line reports the 3 changes since the last line and the 2 held back, got \"%s\"", t);
}

static void test_quiet_hold_without_event_is_not_printed(void) {
    // held events are reported with the next printed event, not on a timer
    anomaly_t a;
    char t[CAP];
    anomaly_init(&a);
    check(&a, 1000, 0, 0, t);
    check(&a, 2000, 1, 0, t);                       // printed
    CHECK(!check(&a, 4000, 2, 0, t), "held");
    CHECK(!check(&a, 15000, 2, 0, t), "no event 13 s after the printed line: nothing printed (no timer)");
    CHECK(t[0] == 0, "no text without an event");
}

static void test_event_after_10s_prints_the_held_ones(void) {
    anomaly_t a;
    char t[CAP];
    anomaly_init(&a);
    check(&a, 1000, 0, 0, t);
    check(&a, 2000, 1, 0, t);                       // printed
    check(&a, 4000, 2, 0, t);                       // held
    CHECK(check(&a, 13000, 3, 0, t), "an event 11 s after the printed line: prints");
    CHECK(strcmp(t, "MARK AUDIO anomaly: underrun x2 (total underrun 3, overrun 0, suppressed 1)") == 0,
          "the held change and this one are in the line, got \"%s\"", t);
}

static void test_quiet_10s_prints_at_once(void) {
    anomaly_t a;
    char t[CAP];
    anomaly_init(&a);
    check(&a, 1000, 0, 0, t);
    CHECK(check(&a, 2000, 1, 0, t), "first event printed");
    CHECK(check(&a, 12000, 2, 0, t), "an event 10 s after the printed line prints at once");
    CHECK(strcmp(t, "MARK AUDIO anomaly: underrun x1 (total underrun 2, overrun 0)") == 0,
          "no held part after a quiet 10 s, got \"%s\"", t);
}

static void test_counter_reset_takes_the_new_total(void) {
    // "pat off" clears the ring counters: 500 -> 0 is a reset with change 0; 0 -> 2 is a change of 2, no wrap
    anomaly_t a;
    char t[CAP];
    anomaly_init(&a);
    check(&a, 1000, 500, 0, t);                    // recorded
    CHECK(!check(&a, 2000, 0, 0, t), "reset 500 -> 0: no event, no print");
    CHECK(check(&a, 40000, 2, 0, t), "0 -> 2 after the reset: a change of 2 prints");
    CHECK(strcmp(t, "MARK AUDIO anomaly: underrun x2 (total underrun 2, overrun 0)") == 0,
          "no wrapped number after a reset, got \"%s\"", t);
}

static void test_overrun_and_underrun_together(void) {
    anomaly_t a;
    char t[CAP];
    anomaly_init(&a);
    check(&a, 1000, 0, 0, t);
    CHECK(check(&a, 2000, 1, 2, t), "one underrun and two overruns in one step: one line");
    CHECK(strcmp(t, "MARK AUDIO anomaly: underrun x1, overrun x2 (total underrun 1, overrun 2)") == 0,
          "both kinds in one line, got \"%s\"", t);
}

static void test_overrun_alone(void) {
    anomaly_t a;
    char t[CAP];
    anomaly_init(&a);
    check(&a, 1000, 0, 0, t);
    CHECK(check(&a, 2000, 0, 1, t), "first overrun prints at once");
    CHECK(strcmp(t, "MARK AUDIO anomaly: overrun x1 (total underrun 0, overrun 1)") == 0,
          "overrun text, got \"%s\"", t);
}

static void test_no_event_after_a_print_changes_nothing(void) {
    anomaly_t a;
    char t[CAP];
    anomaly_init(&a);
    check(&a, 1000, 0, 0, t);
    check(&a, 2000, 1, 0, t);                       // printed
    CHECK(!check(&a, 2500, 1, 0, t), "no change: no print");
    CHECK(!check(&a, 3000, 1, 0, t), "still no change: no print");
}

static void test_text_fits_the_buffer(void) {
    anomaly_t a;
    char t[24];
    anomaly_init(&a);
    anomaly_check(&a, 1000, 0, 0, t, sizeof t);
    CHECK(anomaly_check(&a, 2000, 4000000000u, 0, t, sizeof t), "a big total prints");
    CHECK(strlen(t) < sizeof t, "the text is NUL-terminated inside a small buffer, got \"%s\"", t);
}

static void test_line_is_level_1(void) {
    anomaly_t a;
    char t[CAP];
    anomaly_init(&a);
    check(&a, 1000, 0, 0, t);
    CHECK(check(&a, 2000, 1, 0, t), "a line to classify");
    CHECK(loglevel_of(t) == 1, "the anomaly line is level 1, got %u", loglevel_of(t));
    loglevel_set(0);
    CHECK(!loglevel_pass(t), "at level 0 the anomaly line is not shown");
    loglevel_set(1);
    CHECK(loglevel_pass(t), "at level 1 the anomaly line is shown");
    loglevel_set(0);
}

int main(void) {
    test_first_call_does_not_print();
    test_quiet_start_prints_nothing();
    test_first_event_prints_at_once();
    test_events_within_10s_are_held_and_reported_with_the_next_line();
    test_quiet_hold_without_event_is_not_printed();
    test_event_after_10s_prints_the_held_ones();
    test_quiet_10s_prints_at_once();
    test_counter_reset_takes_the_new_total();
    test_overrun_and_underrun_together();
    test_overrun_alone();
    test_no_event_after_a_print_changes_nothing();
    test_text_fits_the_buffer();
    test_line_is_level_1();
    if (!failures) printf("OK: all anomaly tests passed\n");
    return failures ? 1 : 0;
}
