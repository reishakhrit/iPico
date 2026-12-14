// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/car_order.c firmware/probe/ams.c firmware/probe/tests/test_car_order.c
// Pure state machine of the car orders (IPICO-191 / IPICO-192), with replays of the car log ble-190311.
#include <stdio.h>
#include <string.h>

#include "ams.h"
#include "car_order.h"

// IPICO-191 (not in car_order.h yet): placeholders so the test links before the implementation exists. The definitions in
// car_order.c override them (weak symbols). The placeholders return values no rule produces, so the cases below fail on
// their assertions. The developer deletes this block.
__attribute__((weak)) void co_init(car_order_t *s, uint32_t total) {
    (void)s;
    (void)total;
}
__attribute__((weak)) void co_reset(car_order_t *s, uint32_t current) {
    (void)s;
    (void)current;
}
__attribute__((weak)) co_out_t co_radio(car_order_t *s, co_radio_kind_t kind, uint32_t n, uint32_t pos_ms, uint32_t now_ms) {
    (void)s;
    (void)kind;
    (void)n;
    (void)pos_ms;
    (void)now_ms;
    return (co_out_t){CO_CMD_NONE, false, 0, false, false, 0};
}
__attribute__((weak)) co_out_t co_att_ack(car_order_t *s, bool ok, uint32_t pos_ms, uint32_t now_ms) {
    (void)s;
    (void)ok;
    (void)pos_ms;
    (void)now_ms;
    return (co_out_t){CO_CMD_NONE, false, 0, false, false, 0};
}
__attribute__((weak)) co_out_t co_title(car_order_t *s, uint32_t pos_ms, uint32_t now_ms) {
    (void)s;
    (void)pos_ms;
    (void)now_ms;
    return (co_out_t){CO_CMD_NONE, false, 0, false, false, 0};
}
__attribute__((weak)) co_out_t co_tick(car_order_t *s, uint32_t pos_ms, uint32_t now_ms) {
    (void)s;
    (void)pos_ms;
    (void)now_ms;
    return (co_out_t){CO_CMD_NONE, false, 0, false, false, 0};
}
__attribute__((weak)) uint32_t co_current(const car_order_t *s) {
    (void)s;
    return 0xFFFFFFFFu;
}
__attribute__((weak)) uint32_t co_known_by_radio(const car_order_t *s) {
    (void)s;
    return 0xFFFFFFFFu;
}
__attribute__((weak)) uint8_t co_queue_len(const car_order_t *s) {
    (void)s;
    return 0xFFu;
}
__attribute__((weak)) uint8_t co_expected_titles(const car_order_t *s) {
    (void)s;
    return 0xFFu;
}
__attribute__((weak)) bool co_busy(const car_order_t *s) {
    (void)s;
    return true;
}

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

// The output of one call: the command, the 27 01 (and its number when sent), ignored, dropped, settled.
static void out_is(const char *name, co_out_t o, co_cmd_t send, bool s27, uint32_t num, bool ign, bool drop,
                   uint8_t settled) {
    CHECK(o.send == send && o.send_27_01 == s27 && (!s27 || o.number == num) && o.ignored == ign && o.dropped == drop &&
              o.settled == settled,
          "%s: send %d (want %d), 27 01 %d (want %d) number %u (want %u), ignored %d (want %d), dropped %d (want %d), "
          "settled %d (want %d)",
          name, (int)o.send, (int)send, o.send_27_01, s27, o.number, num, o.ignored, ign, o.dropped, drop, o.settled,
          settled);
}

// IPICO-191: the phone-side switch, the board's own 27 01 and the first Previous of a START with one switch (T=1) must
// all end in the same state; this helper keeps the setup of the cases below short.
// Setup: total 10, the radio knows 4 (C = R = 4).
static void setup4(car_order_t *s) {
    co_init(s, 10);
    co_reset(s, 4);
}

int main(void) {
    car_order_t s;

    // Phone-side switch (a title with no command of ours): C follows the phone, 27 01 goes at once with the new number.
    setup4(&s);
    out_is("title, no order: phone-side switch", co_title(&s, 0, 1000), CO_CMD_NONE, true, 5, false, false, 0);
    CHECK(co_current(&s) == 5 && co_known_by_radio(&s) == 5 && !co_busy(&s), "switch: C %u, R %u, busy %d",
          (unsigned)co_current(&s), (unsigned)co_known_by_radio(&s), co_busy(&s));
    co_init(&s, 10);
    co_reset(&s, 9);
    out_is("switch wrap: 9 -> 0", co_title(&s, 0, 1000), CO_CMD_NONE, true, 0, false, false, 0);
    CHECK(co_current(&s) == 0 && co_known_by_radio(&s) == 0, "wrap: C %u, R %u", (unsigned)co_current(&s),
          (unsigned)co_known_by_radio(&s));

    // Select back one track at 1000 ms: one Previous, the title brings one 27 01 with the new number, settled then.
    setup4(&s);
    out_is("select 3 (back one), pos 1000: one Previous", co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000), CO_CMD_PREV, false,
           0, false, false, 0);
    CHECK(co_current(&s) == 3 && co_busy(&s) && co_expected_titles(&s) == 1, "back one: C %u, titles %u, busy %d",
          (unsigned)co_current(&s), co_expected_titles(&s), co_busy(&s));
    out_is("ack of the Previous: waiting for the title", co_att_ack(&s, true, 1000, 1600), CO_CMD_NONE, false, 0, false,
           false, 0);
    out_is("title: 27 01 number 3 once, settled", co_title(&s, 1000, 1700), CO_CMD_NONE, true, 3, false, false, 1);
    CHECK(!co_busy(&s) && co_known_by_radio(&s) == 3, "back one done: busy %d, R %u", co_busy(&s),
          (unsigned)co_known_by_radio(&s));

    // Select back one track at 4000 ms: two Previous (the first restarts the track), one 27 01 after the title.
    setup4(&s);
    out_is("select 3 (back one), pos 4000: first of two Previous", co_radio(&s, CO_RADIO_SELECT, 3, 4000, 1000),
           CO_CMD_PREV, false, 0, false, false, 0);
    out_is("ack 1: second Previous", co_att_ack(&s, true, 4000, 1600), CO_CMD_PREV, false, 0, false, false, 0);
    out_is("ack 2: waiting for the title", co_att_ack(&s, true, 4000, 2200), CO_CMD_NONE, false, 0, false, false, 0);
    out_is("title: one 27 01 number 3, settled", co_title(&s, 4000, 2300), CO_CMD_NONE, true, 3, false, false, 1);

    // START at 1000 ms with no phone-side switch: nothing is sent, settled at once, no 27 01.
    setup4(&s);
    out_is("START T=0 pos 1000: nothing, settled", co_radio(&s, CO_RADIO_START, 0, 1000, 1000), CO_CMD_NONE, false, 0, false,
           false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 4, "START T=0 1000: busy %d, C %u", co_busy(&s), (unsigned)co_current(&s));

    // START at 4000 ms with no switch: one Previous, no title is expected, so no 27 01 at the end.
    setup4(&s);
    out_is("START T=0 pos 4000: one Previous", co_radio(&s, CO_RADIO_START, 0, 4000, 1000), CO_CMD_PREV, false, 0, false,
           false, 0);
    out_is("START T=0 pos 4000: ack completes it, no 27 01", co_att_ack(&s, true, 4000, 1600), CO_CMD_NONE, false, 0, false,
           false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 4, "START T=0 4000 done: busy %d, C %u", co_busy(&s), (unsigned)co_current(&s));

    // START with one phone-side switch 100 ms before (T=1): C is 5 after the switch; the target is 4 (C - T).
    setup4(&s);
    co_title(&s, 0, 10000);  // the phone moved on to 5 by itself; 27 01 5 sent
    out_is("START T=1 pos 1000: one Previous", co_radio(&s, CO_RADIO_START, 0, 1000, 10100), CO_CMD_PREV, false, 0, false,
           false, 0);
    CHECK(co_current(&s) == 4, "START T=1 1000: C is the target 4, got %u", (unsigned)co_current(&s));
    out_is("START T=1 pos 1000: ack, waiting for the title", co_att_ack(&s, true, 1000, 10700), CO_CMD_NONE, false, 0, false,
           false, 0);
    out_is("START T=1 pos 1000: title, 27 01 number 4 once", co_title(&s, 1000, 10800), CO_CMD_NONE, true, 4, false, false,
           1);

    setup4(&s);
    co_title(&s, 0, 10000);
    out_is("START T=1 pos 4000: first of two Previous", co_radio(&s, CO_RADIO_START, 0, 4000, 10100), CO_CMD_PREV, false, 0,
           false, false, 0);
    out_is("START T=1 pos 4000: second Previous", co_att_ack(&s, true, 4000, 10700), CO_CMD_PREV, false, 0, false, false, 0);
    out_is("START T=1 pos 4000: waiting for the title", co_att_ack(&s, true, 4000, 11300), CO_CMD_NONE, false, 0, false,
           false, 0);
    out_is("START T=1 pos 4000: title, 27 01 number 4 once", co_title(&s, 4000, 11400), CO_CMD_NONE, true, 4, false, false,
           1);

    // Two phone-side switches within 500 ms: T = 2, two Previous at 1000 ms, the target is C - 2.
    setup4(&s);
    co_title(&s, 0, 1000);
    co_title(&s, 0, 1200);
    CHECK(co_current(&s) == 6, "two switches: C %u, want 6", (unsigned)co_current(&s));
    out_is("START T=2 pos 1000: first of two Previous", co_radio(&s, CO_RADIO_START, 0, 1000, 1300), CO_CMD_PREV, false, 0,
           false, false, 0);
    CHECK(co_expected_titles(&s) == 2 && co_current(&s) == 4, "START T=2: titles %u, C %u, want 2 and 4",
          co_expected_titles(&s), (unsigned)co_current(&s));

    // T window: a switch 499 ms before the START counts (T=1); at 500 ms it does not (strict).
    setup4(&s);
    co_title(&s, 0, 1000);
    out_is("T window 499 ms: START counts the switch (one Previous)", co_radio(&s, CO_RADIO_START, 0, 1000, 1499),
           CO_CMD_PREV, false, 0, false, false, 0);
    setup4(&s);
    co_title(&s, 0, 1000);
    out_is("T window 500 ms: START does not count it (nothing, settled)", co_radio(&s, CO_RADIO_START, 0, 1000, 1500),
           CO_CMD_NONE, false, 0, false, false, 1);

    // NEXT (PlayControl Next) is a select of R + 1: one Next when the phone is on R.
    setup4(&s);
    out_is("NEXT with C == R: one Next", co_radio(&s, CO_RADIO_NEXT, 0, 1000, 1000), CO_CMD_NEXT, false, 0, false, false, 0);
    out_is("NEXT: ack, waiting for the title", co_att_ack(&s, true, 1000, 1100), CO_CMD_NONE, false, 0, false, false, 0);
    out_is("NEXT: title, 27 01 number 5 once", co_title(&s, 1000, 1200), CO_CMD_NONE, true, 5, false, false, 1);

    // Select of the same number as C: nothing is sent, settled at once.
    setup4(&s);
    out_is("select 4 (same as C): nothing, settled", co_radio(&s, CO_RADIO_SELECT, 4, 1000, 1000), CO_CMD_NONE, false, 0,
           false, false, 1);
    CHECK(!co_busy(&s), "same number: not busy");

    // Far select: C = 5, n = 8: three Next; 27 01 only after the third title.
    co_init(&s, 10);
    co_reset(&s, 5);
    out_is("far select 8 from 5: first of three Next", co_radio(&s, CO_RADIO_SELECT, 8, 1000, 1000), CO_CMD_NEXT, false, 0,
           false, false, 0);
    out_is("far: ack 1 -> second Next", co_att_ack(&s, true, 1000, 1100), CO_CMD_NEXT, false, 0, false, false, 0);
    out_is("far: ack 2 -> third Next", co_att_ack(&s, true, 1000, 1200), CO_CMD_NEXT, false, 0, false, false, 0);
    out_is("far: ack 3 -> nothing, waiting for titles", co_att_ack(&s, true, 1000, 1300), CO_CMD_NONE, false, 0, false, false,
           0);
    out_is("far: title 1, no 27 01 yet", co_title(&s, 1000, 1400), CO_CMD_NONE, false, 0, false, false, 0);
    out_is("far: title 2, no 27 01 yet", co_title(&s, 1000, 1500), CO_CMD_NONE, false, 0, false, false, 0);
    out_is("far: title 3, 27 01 number 8 once", co_title(&s, 1000, 1600), CO_CMD_NONE, true, 8, false, false, 1);

    // Cyclic wrap both ways: 9 -> 0 is one Next, 0 -> 9 is one Previous; NEXT from R = 9 goes to 0.
    co_init(&s, 10);
    co_reset(&s, 9);
    out_is("wrap: select 0 from 9 is one Next", co_radio(&s, CO_RADIO_SELECT, 0, 1000, 1000), CO_CMD_NEXT, false, 0, false,
           false, 0);
    out_is("wrap: ack", co_att_ack(&s, true, 1000, 1100), CO_CMD_NONE, false, 0, false, false, 0);
    out_is("wrap: title, 27 01 number 0", co_title(&s, 1000, 1200), CO_CMD_NONE, true, 0, false, false, 1);
    co_reset(&s, 0);
    out_is("wrap: select 9 from 0 is one Previous", co_radio(&s, CO_RADIO_SELECT, 9, 1000, 1000), CO_CMD_PREV, false, 0,
           false, false, 0);
    co_reset(&s, 9);
    out_is("wrap: NEXT from R = 9 goes to 0 (one Next)", co_radio(&s, CO_RADIO_NEXT, 0, 1000, 1000), CO_CMD_NEXT, false, 0,
           false, false, 0);

    // Queue of two orders: the first order's 27 01 is NOT sent; the second order starts in the same call; one 27 01 with
    // the second target at the end; settled 2 in total.
    setup4(&s);
    out_is("queue: A select 3, first Previous", co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000), CO_CMD_PREV, false, 0, false,
           false, 0);
    out_is("queue: B select 6 arrives while A runs: queued", co_radio(&s, CO_RADIO_SELECT, 6, 1100, 1100), CO_CMD_NONE, false,
           0, false, false, 0);
    CHECK(co_queue_len(&s) == 1, "queue: length %u, want 1", co_queue_len(&s));
    out_is("queue: A acknowledged, waiting for its title", co_att_ack(&s, true, 1000, 1600), CO_CMD_NONE, false, 0, false,
           false, 0);
    out_is("queue: A title: no 27 01, B starts at once (3 Next)", co_title(&s, 1000, 1700), CO_CMD_NEXT, false, 0, false,
           false, 1);
    CHECK(co_queue_len(&s) == 0 && co_known_by_radio(&s) == 4 && co_current(&s) == 6,
          "queue: queue %u, R %u (no 27 01 for A), C %u", co_queue_len(&s), (unsigned)co_known_by_radio(&s),
          (unsigned)co_current(&s));
    out_is("queue: B ack 1 -> second Next", co_att_ack(&s, true, 1000, 1800), CO_CMD_NEXT, false, 0, false, false, 0);
    out_is("queue: B ack 2 -> third Next", co_att_ack(&s, true, 1000, 1900), CO_CMD_NEXT, false, 0, false, false, 0);
    out_is("queue: B ack 3 -> waiting", co_att_ack(&s, true, 1000, 2000), CO_CMD_NONE, false, 0, false, false, 0);
    out_is("queue: B title 1", co_title(&s, 1000, 2100), CO_CMD_NONE, false, 0, false, false, 0);
    out_is("queue: B title 2", co_title(&s, 1000, 2200), CO_CMD_NONE, false, 0, false, false, 0);
    out_is("queue: B title 3: 27 01 number 6 once, settled", co_title(&s, 1000, 2300), CO_CMD_NONE, true, 6, false, false, 1);
    CHECK(!co_busy(&s) && co_known_by_radio(&s) == 6, "queue done: busy %d, R %u", co_busy(&s),
          (unsigned)co_known_by_radio(&s));

    // Queue drains into a no-op (IPICO-191 rule, 14.12.2026): order 1 selects 3 (back one, titles expected), a queued
    // SELECT 3 arrives meanwhile (a no-op: its number is the target of order 1). When order 1's title arrives the queue is
    // not empty, so no 27 01 for order 1; the no-op starts and completes at once; the queue is empty and R (4) != C (3),
    // so exactly one 27 01 with C goes out in the same call (settled 2: order 1 and the no-op).
    setup4(&s);
    out_is("no-op drain: order 1 select 3, first Previous", co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000), CO_CMD_PREV, false,
           0, false, false, 0);
    out_is("no-op drain: queued SELECT 3 (same as the target of order 1)", co_radio(&s, CO_RADIO_SELECT, 3, 1100, 1100),
           CO_CMD_NONE, false, 0, false, false, 0);
    CHECK(co_queue_len(&s) == 1, "no-op drain: queue %u, want 1", co_queue_len(&s));
    out_is("no-op drain: order 1 acknowledged, waiting for its title", co_att_ack(&s, true, 1000, 1600), CO_CMD_NONE, false,
           0, false, false, 0);
    out_is("no-op drain: order 1 title: queued no-op completes, exactly one 27 01 number 3, settled 2",
           co_title(&s, 1000, 1700), CO_CMD_NONE, true, 3, false, false, 2);
    CHECK(!co_busy(&s) && co_queue_len(&s) == 0 && co_known_by_radio(&s) == 3 && co_current(&s) == 3,
          "no-op drain done: busy %d, queue %u, R %u, C %u", co_busy(&s), co_queue_len(&s),
          (unsigned)co_known_by_radio(&s), (unsigned)co_current(&s));

    // START with T == 0 and C == R sends no 27 01 at the end (no-op or one Previous); checked again under the new rule.
    setup4(&s);
    out_is("START T=0, C == R, pos 1000: no 27 01", co_radio(&s, CO_RADIO_START, 0, 1000, 1000), CO_CMD_NONE, false, 0,
           false, false, 1);
    out_is("START T=0, C == R, pos 4000: one Previous, no 27 01 at the end", co_radio(&s, CO_RADIO_START, 0, 4000, 1000),
           CO_CMD_PREV, false, 0, false, false, 0);
    out_is("START T=0, C == R, pos 4000: ack completes it, no 27 01", co_att_ack(&s, true, 4000, 1600), CO_CMD_NONE, false,
           0, false, false, 1);

    // Queue full: one order running and four queued; the fifth radio command is dropped and settled at once.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    co_radio(&s, CO_RADIO_SELECT, 5, 1000, 1000);
    co_radio(&s, CO_RADIO_SELECT, 6, 1000, 1000);
    co_radio(&s, CO_RADIO_SELECT, 7, 1000, 1000);
    co_radio(&s, CO_RADIO_SELECT, 8, 1000, 1000);
    CHECK(co_queue_len(&s) == CO_QUEUE_MAX, "queue full: length %u, want %u", co_queue_len(&s), CO_QUEUE_MAX);
    out_is("queue full: fifth queued order dropped, settled", co_radio(&s, CO_RADIO_SELECT, 9, 1000, 1000), CO_CMD_NONE, false,
           0, false, true, 1);
    CHECK(co_queue_len(&s) == CO_QUEUE_MAX, "queue full: length stays %u", co_queue_len(&s));

    // Timeout: the order's commands are acknowledged and its title does not come. At 5999 ms nothing happens; at 6000 ms
    // the order completes with 27 01 (the queue is empty).
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    co_att_ack(&s, true, 1000, 1000);
    out_is("timeout 5999 ms: nothing", co_tick(&s, 1000, 6999), CO_CMD_NONE, false, 0, false, false, 0);
    CHECK(co_busy(&s), "timeout 5999: still busy");
    out_is("timeout 6000 ms: 27 01 number 3, settled", co_tick(&s, 1000, 7000), CO_CMD_NONE, true, 3, false, false, 1);
    CHECK(!co_busy(&s) && co_expected_titles(&s) == 0, "timeout done: busy %d, titles %u", co_busy(&s),
          co_expected_titles(&s));

    // Timeout with a queued order: the first order completes without 27 01, the queued one starts in the same call.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    co_radio(&s, CO_RADIO_SELECT, 5, 1100, 1100);
    co_att_ack(&s, true, 1000, 1000);
    out_is("timeout with queue 5999: nothing", co_tick(&s, 1000, 6999), CO_CMD_NONE, false, 0, false, false, 0);
    out_is("timeout with queue 6000: queued order starts (2 Next), no 27 01", co_tick(&s, 1000, 7000), CO_CMD_NEXT, false,
           0, false, false, 1);
    CHECK(co_current(&s) == 5 && co_queue_len(&s) == 0, "timeout with queue: C %u, queue %u", (unsigned)co_current(&s),
          co_queue_len(&s));

    // ATT failure: the remaining commands are cancelled, the order completes as on timeout (27 01 with its target).
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    out_is("ATT failure, one command: 27 01 number 3, settled", co_att_ack(&s, false, 1000, 1100), CO_CMD_NONE, true, 3,
           false, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 3, "ATT failure: busy %d, C %u", co_busy(&s), (unsigned)co_current(&s));
    // ATT failure on the first of two Previous: the second is not sent.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 4000, 1000);
    out_is("ATT failure, first of two: second not sent, 27 01 number 3, settled", co_att_ack(&s, false, 4000, 1100),
           CO_CMD_NONE, true, 3, false, false, 1);

    // Ignore: a 'back' select within 500 ms after our 27 01 is ignored; the 27 01 is sent again with the current number.
    // Base: the phone moves to 3 by itself at 1000 ms (27 01 number 3).
    co_init(&s, 10);
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore delta 0: ignored, 27 01 number 3 again", co_radio(&s, CO_RADIO_SELECT, 2, 0, 1000), CO_CMD_NONE, true, 3,
           true, false, 1);
    CHECK(!co_busy(&s), "ignore delta 0: not busy");
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore delta 210: ignored", co_radio(&s, CO_RADIO_SELECT, 2, 0, 1210), CO_CMD_NONE, true, 3, true, false, 1);
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore delta 500 (inclusive): ignored", co_radio(&s, CO_RADIO_SELECT, 2, 0, 1500), CO_CMD_NONE, true, 3, true,
           false, 1);
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore delta 501: executed (one Previous)", co_radio(&s, CO_RADIO_SELECT, 2, 1000, 1501), CO_CMD_PREV, false, 0,
           false, false, 0);
    // At most one ignore per 27 01: the second back select of the same 27 01 (at 300 ms) is executed.
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore: first back select at 210 ms ignored", co_radio(&s, CO_RADIO_SELECT, 2, 0, 1210), CO_CMD_NONE, true, 3,
           true, false, 1);
    out_is("ignore: second back select for the same 27 01 executed", co_radio(&s, CO_RADIO_SELECT, 2, 1000, 1300),
           CO_CMD_PREV, false, 0, false, false, 0);
    // A forward select at 210 ms is not ignored.
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore: forward select at 210 ms executed (one Next)", co_radio(&s, CO_RADIO_SELECT, 4, 1000, 1210),
           CO_CMD_NEXT, false, 0, false, false, 0);
    // Same number at 210 ms: nothing (not an ignore).
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore: same number at 210 ms: nothing, settled", co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1210), CO_CMD_NONE, false,
           0, false, false, 1);
    // Without a 27 01 known (after co_reset) a back select is executed at once.
    co_reset(&s, 2);
    out_is("ignore: no 27 01 known: back select executed", co_radio(&s, CO_RADIO_SELECT, 1, 1000, 1210), CO_CMD_PREV, false,
           0, false, false, 0);
    // Wrap-safe window: 27 01 at 0xFFFFFFF0 ms, the back select at 0x10 ms (delta 32): ignored.
    co_reset(&s, 2);
    co_title(&s, 0, 0xFFFFFFF0u);
    out_is("ignore: wrap, delta 32 ms: ignored", co_radio(&s, CO_RADIO_SELECT, 2, 0, 0x10u), CO_CMD_NONE, true, 3, true,
           false, 1);

    // co_reset clears an order in flight, the queue and the windows.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    co_radio(&s, CO_RADIO_SELECT, 5, 1100, 1100);
    co_reset(&s, 7);
    CHECK(!co_busy(&s) && co_queue_len(&s) == 0 && co_expected_titles(&s) == 0, "co_reset: busy %d, queue %u, titles %u",
          co_busy(&s), co_queue_len(&s), co_expected_titles(&s));
    CHECK(co_current(&s) == 7 && co_known_by_radio(&s) == 7, "co_reset: C %u, R %u", (unsigned)co_current(&s),
          (unsigned)co_known_by_radio(&s));
    out_is("co_reset: no ignore window after reset (no 27 01 known)", co_radio(&s, CO_RADIO_SELECT, 6, 1000, 1000),
           CO_CMD_PREV, false, 0, false, false, 0);

    // Replay 1 of ble-190311 (12.12.2026): total 10, the radio knows 4.
    co_init(&s, 10);
    co_reset(&s, 4);
    out_is("replay 1: 71578 START pos 5000: one Previous", co_radio(&s, CO_RADIO_START, 0, 5000, 71578), CO_CMD_PREV, false,
           0, false, false, 0);
    out_is("replay 1: 72200 ack: settled, no 27 01", co_att_ack(&s, true, 5000, 72200), CO_CMD_NONE, false, 0, false, false,
           1);
    out_is("replay 1: 74908 SELECT 3 pos 2700: one Previous (diff -1)", co_radio(&s, CO_RADIO_SELECT, 3, 2700, 74908),
           CO_CMD_PREV, false, 0, false, false, 0);
    out_is("replay 1: 75548 ack: waiting for the title", co_att_ack(&s, true, 2700, 75548), CO_CMD_NONE, false, 0, false,
           false, 0);
    out_is("replay 1: 77348 title: 27 01 number 3 once", co_title(&s, 2700, 77348), CO_CMD_NONE, true, 3, false, false, 1);
    out_is("replay 1: 77563 SELECT 2 (215 ms after 27 01): ignored, 27 01 number 3 again", co_radio(&s, CO_RADIO_SELECT, 2, 0,
           77563),
           CO_CMD_NONE, true, 3, true, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 3, "replay 1 end: busy %d, C %u (want 3)", co_busy(&s),
          (unsigned)co_current(&s));

    // Replay 2 of ble-190311: total 10, the radio knows 4. The ACK time of the START (454311) is not in the brief: 456000
    // is an assumption (the phone answers after 0.6-1.8 s, IPICO-191), to be confirmed.
    co_init(&s, 10);
    co_reset(&s, 4);
    out_is("replay 2: 454311 START pos 5000: one Previous", co_radio(&s, CO_RADIO_START, 0, 5000, 454311), CO_CMD_PREV, false,
           0, false, false, 0);
    out_is("replay 2: ack of the START (assumed 456000)", co_att_ack(&s, true, 5000, 456000), CO_CMD_NONE, false, 0, false,
           false, 1);
    out_is("replay 2: 457707 SELECT 3 pos 3400: one Previous", co_radio(&s, CO_RADIO_SELECT, 3, 3400, 457707), CO_CMD_PREV,
           false, 0, false, false, 0);
    out_is("replay 2: 458202 ack: waiting for the title", co_att_ack(&s, true, 3400, 458202), CO_CMD_NONE, false, 0, false,
           false, 0);
    out_is("replay 2: 459249 title: 27 01 number 3 once", co_title(&s, 3400, 459249), CO_CMD_NONE, true, 3, false, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 3, "replay 2 end: busy %d, C %u (want 3)", co_busy(&s),
          (unsigned)co_current(&s));

    if (!failures) printf("OK: all car_order tests passed\n");
    return failures ? 1 : 0;
}
