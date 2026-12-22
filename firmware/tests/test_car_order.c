// cc -std=c11 -Wall -Wextra -I firmware firmware/car_order.c firmware/ams.c firmware/tests/test_car_order.c
// Pure state machine of the car orders (IPICO-191 / IPICO-192), with replays of the car log ble-190311.
// Round 3 (owner 14.12.2026 and senior's review): every radio command is answered in every outcome (ack_arrival for the
// command that just arrived, settled for earlier orders, FIFO); ATT failure and in-flight timeout cancel the rest and move C
// by the confirmed commands only; NEXT is based on the radio number; T is taken at arrival; the ignore check runs at arrival
// always; a same-number select while an order runs is a no-op; co_reset returns the settled count.
#include <stdio.h>
#include <string.h>

#include "ams.h"
#include "car_order.h"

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

// The output of one call: the command, the 27 01 (and its number when sent), ignored, dropped, ack_arrival, settled.
static void out_is(const char *name, co_out_t o, co_cmd_t send, bool s27, uint32_t num, bool ign, bool drop, bool ack,
                   uint8_t settled) {
    CHECK(o.send == send && o.send_27_01 == s27 && (!s27 || o.number == num) && o.ignored == ign && o.dropped == drop &&
              o.ack_arrival == ack && o.settled == settled,
          "%s: send %d (want %d), 27 01 %d (want %d) number %u (want %u), ignored %d (want %d), dropped %d (want %d), "
          "ack_arrival %d (want %d), settled %d (want %d)",
          name, (int)o.send, (int)send, o.send_27_01, s27, o.number, num, o.ignored, ign, o.dropped, drop, o.ack_arrival,
          ack, o.settled, settled);
}

// Setup: total 10, the radio knows 4 (C = R = 4).
static void setup4(car_order_t *s) {
    co_init(s, 10);
    co_reset(s, 4);
}

int main(void) {
    car_order_t s;

    // Phone-side switch (a title with no command of ours): C follows the phone, 27 01 goes at once with the new number.
    setup4(&s);
    out_is("title, no order: phone-side switch", co_title(&s, 0, 1000), CO_CMD_NONE, true, 5, false, false, false, 0);
    CHECK(co_current(&s) == 5 && co_known_by_radio(&s) == 5 && !co_busy(&s), "switch: C %u, R %u, busy %d",
          (unsigned)co_current(&s), (unsigned)co_known_by_radio(&s), co_busy(&s));
    co_init(&s, 10);
    co_reset(&s, 9);
    out_is("switch wrap: 9 -> 0", co_title(&s, 0, 1000), CO_CMD_NONE, true, 0, false, false, false, 0);
    CHECK(co_current(&s) == 0 && co_known_by_radio(&s) == 0, "wrap: C %u, R %u", (unsigned)co_current(&s),
          (unsigned)co_known_by_radio(&s));

    // Select back one track at 1000 ms: one Previous, the title brings one 27 01 with the new number, settled then.
    setup4(&s);
    out_is("select 3 (back one), pos 1000: one Previous", co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000), CO_CMD_PREV, false,
           0, false, false, false, 0);
    CHECK(co_current(&s) == 3 && co_busy(&s) && co_expected_titles(&s) == 1, "back one: C %u, titles %u, busy %d",
          (unsigned)co_current(&s), co_expected_titles(&s), co_busy(&s));
    CHECK(co_radio_number(&s) == 3, "select 3: radio number %u, want 3", (unsigned)co_radio_number(&s));
    out_is("ack of the Previous: waiting for the title", co_att_ack(&s, true, 1000, 1600), CO_CMD_NONE, false, 0, false,
           false, false, 0);
    out_is("title: 27 01 number 3 once, settled", co_title(&s, 1000, 1700), CO_CMD_NONE, true, 3, false, false, false, 1);
    CHECK(!co_busy(&s) && co_known_by_radio(&s) == 3, "back one done: busy %d, R %u", co_busy(&s),
          (unsigned)co_known_by_radio(&s));

    // Select back one track at 4000 ms: two Previous (the first restarts the track), one 27 01 after the title.
    setup4(&s);
    out_is("select 3 (back one), pos 4000: first of two Previous", co_radio(&s, CO_RADIO_SELECT, 3, 4000, 1000),
           CO_CMD_PREV, false, 0, false, false, false, 0);
    out_is("ack 1: second Previous", co_att_ack(&s, true, 4000, 1600), CO_CMD_PREV, false, 0, false, false, false, 0);
    out_is("ack 2: waiting for the title", co_att_ack(&s, true, 4000, 2200), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("title: one 27 01 number 3, settled", co_title(&s, 4000, 2300), CO_CMD_NONE, true, 3, false, false, false, 1);

    // START at 1000 ms with no phone-side switch: nothing is sent; the arriving command is answered at once (ack_arrival).
    setup4(&s);
    out_is("START T=0 pos 1000: nothing, answered at arrival", co_radio(&s, CO_RADIO_START, 0, 1000, 1000), CO_CMD_NONE, false,
           0, false, false, true, 0);
    CHECK(!co_busy(&s) && co_current(&s) == 4, "START T=0 1000: busy %d, C %u", co_busy(&s), (unsigned)co_current(&s));

    // START at 4000 ms with no switch: one Previous, no title is expected, so no 27 01 at the end.
    setup4(&s);
    out_is("START T=0 pos 4000: one Previous", co_radio(&s, CO_RADIO_START, 0, 4000, 1000), CO_CMD_PREV, false, 0, false,
           false, false, 0);
    out_is("START T=0 pos 4000: ack completes it, no 27 01", co_att_ack(&s, true, 4000, 1600), CO_CMD_NONE, false, 0, false,
           false, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 4, "START T=0 4000 done: busy %d, C %u", co_busy(&s), (unsigned)co_current(&s));

    // START with one phone-side switch 100 ms before (T=1): C is 5 after the switch; the target is 4 (C - T).
    setup4(&s);
    co_title(&s, 0, 10000);  // the phone moved on to 5 by itself; 27 01 5 sent
    out_is("START T=1 pos 1000: one Previous", co_radio(&s, CO_RADIO_START, 0, 1000, 10100), CO_CMD_PREV, false, 0, false,
           false, false, 0);
    CHECK(co_current(&s) == 4, "START T=1 1000: C is the target 4, got %u", (unsigned)co_current(&s));
    out_is("START T=1 pos 1000: ack, waiting for the title", co_att_ack(&s, true, 1000, 10700), CO_CMD_NONE, false, 0, false,
           false, false, 0);
    out_is("START T=1 pos 1000: title, 27 01 number 4 once", co_title(&s, 1000, 10800), CO_CMD_NONE, true, 4, false, false,
           false, 1);

    setup4(&s);
    co_title(&s, 0, 10000);
    out_is("START T=1 pos 4000: first of two Previous", co_radio(&s, CO_RADIO_START, 0, 4000, 10100), CO_CMD_PREV, false, 0,
           false, false, false, 0);
    out_is("START T=1 pos 4000: second Previous", co_att_ack(&s, true, 4000, 10700), CO_CMD_PREV, false, 0, false, false,
           false, 0);
    out_is("START T=1 pos 4000: waiting for the title", co_att_ack(&s, true, 4000, 11300), CO_CMD_NONE, false, 0, false,
           false, false, 0);
    out_is("START T=1 pos 4000: title, 27 01 number 4 once", co_title(&s, 4000, 11400), CO_CMD_NONE, true, 4, false, false,
           false, 1);

    // Two phone-side switches within 500 ms: T = 2, two Previous at 1000 ms, the target is C - 2.
    setup4(&s);
    co_title(&s, 0, 1000);
    co_title(&s, 0, 1200);
    CHECK(co_current(&s) == 6, "two switches: C %u, want 6", (unsigned)co_current(&s));
    out_is("START T=2 pos 1000: first of two Previous", co_radio(&s, CO_RADIO_START, 0, 1000, 1300), CO_CMD_PREV, false, 0,
           false, false, false, 0);
    CHECK(co_expected_titles(&s) == 2 && co_current(&s) == 4, "START T=2: titles %u, C %u, want 2 and 4",
          co_expected_titles(&s), (unsigned)co_current(&s));

    // T window: a switch 499 ms before the START counts (T=1); at 500 ms it does not (strict).
    setup4(&s);
    co_title(&s, 0, 1000);
    out_is("T window 499 ms: START counts the switch (one Previous)", co_radio(&s, CO_RADIO_START, 0, 1000, 1499),
           CO_CMD_PREV, false, 0, false, false, false, 0);
    setup4(&s);
    co_title(&s, 0, 1000);
    out_is("T window 500 ms: START does not count it (answered at arrival)", co_radio(&s, CO_RADIO_START, 0, 1000, 1500),
           CO_CMD_NONE, false, 0, false, false, true, 0);

    // NEXT (PlayControl Next) is a select of the radio number + 1: one Next when the radio number is 4 and C is 4.
    setup4(&s);
    out_is("NEXT with C == R: one Next", co_radio(&s, CO_RADIO_NEXT, 0, 1000, 1000), CO_CMD_NEXT, false, 0, false, false, false,
           0);
    out_is("NEXT: ack, waiting for the title", co_att_ack(&s, true, 1000, 1100), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("NEXT: title, 27 01 number 5 once", co_title(&s, 1000, 1200), CO_CMD_NONE, true, 5, false, false, false, 1);

    // Select of the same number as C (idle): nothing is sent; the command is answered at arrival.
    setup4(&s);
    out_is("select 4 (same as C): nothing, answered at arrival", co_radio(&s, CO_RADIO_SELECT, 4, 1000, 1000), CO_CMD_NONE,
           false, 0, false, false, true, 0);
    CHECK(!co_busy(&s), "same number: not busy");

    // Far select: C = 5, n = 8: three Next; 27 01 only after the third title.
    co_init(&s, 10);
    co_reset(&s, 5);
    out_is("far select 8 from 5: first of three Next", co_radio(&s, CO_RADIO_SELECT, 8, 1000, 1000), CO_CMD_NEXT, false, 0,
           false, false, false, 0);
    out_is("far: ack 1 -> second Next", co_att_ack(&s, true, 1000, 1100), CO_CMD_NEXT, false, 0, false, false, false, 0);
    out_is("far: ack 2 -> third Next", co_att_ack(&s, true, 1000, 1200), CO_CMD_NEXT, false, 0, false, false, false, 0);
    out_is("far: ack 3 -> nothing, waiting for titles", co_att_ack(&s, true, 1000, 1300), CO_CMD_NONE, false, 0, false, false,
           false, 0);
    out_is("far: title 1, no 27 01 yet", co_title(&s, 1000, 1400), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("far: title 2, no 27 01 yet", co_title(&s, 1000, 1500), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("far: title 3, 27 01 number 8 once", co_title(&s, 1000, 1600), CO_CMD_NONE, true, 8, false, false, false, 1);

    // Cyclic wrap both ways: 9 -> 0 is one Next, 0 -> 9 is one Previous; NEXT from the radio number 9 goes to 0.
    co_init(&s, 10);
    co_reset(&s, 9);
    out_is("wrap: select 0 from 9 is one Next", co_radio(&s, CO_RADIO_SELECT, 0, 1000, 1000), CO_CMD_NEXT, false, 0, false,
           false, false, 0);
    out_is("wrap: ack", co_att_ack(&s, true, 1000, 1100), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("wrap: title, 27 01 number 0", co_title(&s, 1000, 1200), CO_CMD_NONE, true, 0, false, false, false, 1);
    co_reset(&s, 0);
    out_is("wrap: select 9 from 0 is one Previous", co_radio(&s, CO_RADIO_SELECT, 9, 1000, 1000), CO_CMD_PREV, false, 0,
           false, false, false, 0);
    co_reset(&s, 9);
    out_is("wrap: NEXT from the radio number 9 goes to 0 (one Next)", co_radio(&s, CO_RADIO_NEXT, 0, 1000, 1000), CO_CMD_NEXT,
           false, 0, false, false, false, 0);

    // Queue of two orders: the first order's 27 01 is NOT sent; the second order starts in the same call; one 27 01 with
    // the second target at the end; settled 2 in total.
    setup4(&s);
    out_is("queue: A select 3, first Previous", co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000), CO_CMD_PREV, false, 0, false,
           false, false, 0);
    out_is("queue: B select 6 arrives while A runs: queued", co_radio(&s, CO_RADIO_SELECT, 6, 1100, 1100), CO_CMD_NONE, false,
           0, false, false, false, 0);
    CHECK(co_queue_len(&s) == 1, "queue: length %u, want 1", co_queue_len(&s));
    out_is("queue: A acknowledged, waiting for its title", co_att_ack(&s, true, 1000, 1600), CO_CMD_NONE, false, 0, false,
           false, false, 0);
    out_is("queue: A title: no 27 01, B starts at once (3 Next)", co_title(&s, 1000, 1700), CO_CMD_NEXT, false, 0, false,
           false, false, 1);
    CHECK(co_queue_len(&s) == 0 && co_known_by_radio(&s) == 4 && co_current(&s) == 6,
          "queue: queue %u, R %u (no 27 01 for A), C %u", co_queue_len(&s), (unsigned)co_known_by_radio(&s),
          (unsigned)co_current(&s));
    out_is("queue: B ack 1 -> second Next", co_att_ack(&s, true, 1000, 1800), CO_CMD_NEXT, false, 0, false, false, false, 0);
    out_is("queue: B ack 2 -> third Next", co_att_ack(&s, true, 1000, 1900), CO_CMD_NEXT, false, 0, false, false, false, 0);
    out_is("queue: B ack 3 -> waiting", co_att_ack(&s, true, 1000, 2000), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("queue: B title 1", co_title(&s, 1000, 2100), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("queue: B title 2", co_title(&s, 1000, 2200), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("queue: B title 3: 27 01 number 6 once, settled", co_title(&s, 1000, 2300), CO_CMD_NONE, true, 6, false, false, false,
           1);
    CHECK(!co_busy(&s) && co_known_by_radio(&s) == 6, "queue done: busy %d, R %u", co_busy(&s),
          (unsigned)co_known_by_radio(&s));

    // Queue drains into a no-op (owner rule): order 1 selects 3 (back one, titles expected). A queued START with T == 0 at
    // pos 1000 arrives meanwhile (a no-op at its start). When order 1's title arrives the queue is not empty, so no 27 01
    // for order 1; the START starts and completes at once; the queue is empty and R (4) != C (3), so exactly one 27 01
    // with C goes out in the same call (settled 2: order 1 and the queued START).
    setup4(&s);
    out_is("no-op drain: order 1 select 3, first Previous", co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000), CO_CMD_PREV, false,
           0, false, false, false, 0);
    out_is("no-op drain: queued START (no switch: a no-op at its start)", co_radio(&s, CO_RADIO_START, 0, 1000, 1100),
           CO_CMD_NONE, false, 0, false, false, false, 0);
    CHECK(co_queue_len(&s) == 1, "no-op drain: queue %u, want 1", co_queue_len(&s));
    out_is("no-op drain: order 1 acknowledged, waiting for its title", co_att_ack(&s, true, 1000, 1600), CO_CMD_NONE, false,
           0, false, false, false, 0);
    out_is("no-op drain: order 1 title: queued START completes, exactly one 27 01 number 3, settled 2",
           co_title(&s, 1000, 1700), CO_CMD_NONE, true, 3, false, false, false, 2);
    CHECK(!co_busy(&s) && co_queue_len(&s) == 0 && co_known_by_radio(&s) == 3 && co_current(&s) == 3,
          "no-op drain done: busy %d, queue %u, R %u, C %u", co_busy(&s), co_queue_len(&s),
          (unsigned)co_known_by_radio(&s), (unsigned)co_current(&s));

    // START with T == 0 and C == R sends no 27 01 at the end (no-op or one Previous).
    setup4(&s);
    out_is("START T=0, C == R, pos 1000: answered at arrival, no 27 01", co_radio(&s, CO_RADIO_START, 0, 1000, 1000),
           CO_CMD_NONE, false, 0, false, false, true, 0);
    out_is("START T=0, C == R, pos 4000: one Previous, no 27 01 at the end", co_radio(&s, CO_RADIO_START, 0, 4000, 1000),
           CO_CMD_PREV, false, 0, false, false, false, 0);
    out_is("START T=0, C == R, pos 4000: ack completes it, no 27 01", co_att_ack(&s, true, 4000, 1600), CO_CMD_NONE, false,
           0, false, false, false, 1);

    // START does not change the radio number: it stays 4 after a START.
    setup4(&s);
    CHECK(co_radio_number(&s) == 4, "reset: radio number %u, want 4", (unsigned)co_radio_number(&s));
    out_is("START does not change the radio number", co_radio(&s, CO_RADIO_START, 0, 1000, 1000), CO_CMD_NONE, false, 0, false,
           false, true, 0);
    CHECK(co_radio_number(&s) == 4, "after START: radio number %u, want 4", (unsigned)co_radio_number(&s));

    // Queue full: one order running and four queued; the fifth radio command is dropped and answered at arrival (settled 0:
    // it does not take the oldest owed ACK).
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    co_radio(&s, CO_RADIO_SELECT, 5, 1000, 1000);
    co_radio(&s, CO_RADIO_SELECT, 6, 1000, 1000);
    co_radio(&s, CO_RADIO_SELECT, 7, 1000, 1000);
    co_radio(&s, CO_RADIO_SELECT, 8, 1000, 1000);
    CHECK(co_queue_len(&s) == CO_QUEUE_MAX, "queue full: length %u, want %u", co_queue_len(&s), CO_QUEUE_MAX);
    out_is("queue full: fifth queued order dropped, answered at arrival", co_radio(&s, CO_RADIO_SELECT, 9, 1000, 1000),
           CO_CMD_NONE, false, 0, false, true, true, 0);
    CHECK(co_queue_len(&s) == CO_QUEUE_MAX, "queue full: length stays %u", co_queue_len(&s));

    // Timeout (title): the order's commands are acknowledged and its title does not come. At 5999 ms nothing happens; at 6000
    // ms the order completes with 27 01 (the queue is empty).
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    co_att_ack(&s, true, 1000, 1000);
    out_is("title timeout 5999 ms: nothing", co_tick(&s, 1000, 6999), CO_CMD_NONE, false, 0, false, false, false, 0);
    CHECK(co_busy(&s), "title timeout 5999: still busy");
    out_is("title timeout 6000 ms: 27 01 number 3, settled", co_tick(&s, 1000, 7000), CO_CMD_NONE, true, 3, false, false, false,
           1);
    CHECK(!co_busy(&s) && co_expected_titles(&s) == 0, "title timeout done: busy %d, titles %u", co_busy(&s),
          co_expected_titles(&s));

    // Title timeout with a queued order: the first order completes without 27 01, the queued one starts in the same call.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    co_radio(&s, CO_RADIO_SELECT, 5, 1100, 1100);
    co_att_ack(&s, true, 1000, 1000);
    out_is("title timeout with queue 5999: nothing", co_tick(&s, 1000, 6999), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("title timeout with queue 6000: queued order starts (2 Next), no 27 01", co_tick(&s, 1000, 7000), CO_CMD_NEXT, false,
           0, false, false, false, 1);
    CHECK(co_current(&s) == 5 && co_queue_len(&s) == 0, "title timeout with queue: C %u, queue %u", (unsigned)co_current(&s),
          co_queue_len(&s));

    // ATT failure (round 3): the remaining commands are cancelled; C follows the CONFIRMED commands only (none confirmed here:
    // C stays at its start, 4); R == C, so no 27 01.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    out_is("ATT failure, one command (back one, pos 1000): C unchanged, nothing sent, settled",
           co_att_ack(&s, false, 1000, 1100), CO_CMD_NONE, false, 0, false, false, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 4, "ATT failure 1000: busy %d, C %u, want C 4", co_busy(&s),
          (unsigned)co_current(&s));
    // Back one at pos 4000 (two Previous): the first ACK fails; nothing confirmed, C unchanged.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 4000, 1000);
    out_is("ATT failure on the first of two Previous: C unchanged, no 27 01", co_att_ack(&s, false, 4000, 1100), CO_CMD_NONE,
           false, 0, false, false, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 4, "ATT fail first of two: busy %d, C %u, want C 4", co_busy(&s),
          (unsigned)co_current(&s));
    // Back one at pos 4000: the first Previous (the restart) is confirmed, the second fails; only the restart is confirmed,
    // so C stays at 4.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 4000, 1000);
    out_is("ATT failure on the second of two Previous (restart confirmed): second ack ok sends the second Previous",
           co_att_ack(&s, true, 4000, 1600), CO_CMD_PREV, false, 0, false, false, false, 0);
    out_is("ATT failure on the second of two Previous: C unchanged, no 27 01", co_att_ack(&s, false, 4000, 2200), CO_CMD_NONE,
           false, 0, false, false, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 4, "ATT fail second of two: busy %d, C %u, want C 4", co_busy(&s),
          (unsigned)co_current(&s));
    // Back three at pos 1000 (three Previous): two confirmed, the third fails; C = 4 - 2 = 2, one 27 01 with 2.
    setup4(&s);
    out_is("back 3 at pos 1000: first of three Previous", co_radio(&s, CO_RADIO_SELECT, 1, 1000, 1000), CO_CMD_PREV, false, 0,
           false, false, false, 0);
    out_is("back 3: ack 1 -> second Previous", co_att_ack(&s, true, 1000, 1100), CO_CMD_PREV, false, 0, false, false, false, 0);
    out_is("back 3: ack 2 -> third Previous", co_att_ack(&s, true, 1000, 1200), CO_CMD_PREV, false, 0, false, false, false, 0);
    out_is("back 3: third fails after two confirmed: C = 2, 27 01 number 2 once, settled",
           co_att_ack(&s, false, 1000, 1300), CO_CMD_NONE, true, 2, false, false, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 2 && co_known_by_radio(&s) == 2, "back 3 failure: busy %d, C %u, R %u",
          co_busy(&s), (unsigned)co_current(&s), (unsigned)co_known_by_radio(&s));
    // Next x3 (select 7 from 4): the first ACK ok, the second fails; one confirmed, C = 4 + 1 = 5, one 27 01 with 5.
    setup4(&s);
    out_is("Next x3: first Next", co_radio(&s, CO_RADIO_SELECT, 7, 1000, 1000), CO_CMD_NEXT, false, 0, false, false, false, 0);
    out_is("Next x3: ack 1 -> second Next", co_att_ack(&s, true, 1000, 1100), CO_CMD_NEXT, false, 0, false, false, false, 0);
    out_is("Next x3: second fails after one confirmed: C = 5, 27 01 number 5 once, settled",
           co_att_ack(&s, false, 1000, 1200), CO_CMD_NONE, true, 5, false, false, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 5, "Next x3 failure: busy %d, C %u, want 5", co_busy(&s),
          (unsigned)co_current(&s));
    // START with a restart (T = 1, pos 4000: two Previous): the restart is confirmed, the second fails; C stays at the start
    // value 5 (the switch), so no 27 01 (R == C).
    setup4(&s);
    co_title(&s, 0, 10000);  // C = R = 5
    out_is("START restart failure: first of two Previous", co_radio(&s, CO_RADIO_START, 0, 4000, 10100), CO_CMD_PREV, false,
           0, false, false, false, 0);
    out_is("START restart failure: ack 1 -> second Previous", co_att_ack(&s, true, 4000, 10700), CO_CMD_PREV, false, 0, false,
           false, false, 0);
    out_is("START restart failure: second fails, C stays 5, no 27 01, settled", co_att_ack(&s, false, 4000, 11300),
           CO_CMD_NONE, false, 0, false, false, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 5, "START restart failure: busy %d, C %u, want 5", co_busy(&s),
          (unsigned)co_current(&s));
    // In-flight timeout: a command written at 1000 ms with no ATT response; at 5999 nothing, at 6000 it is a failure
    // (nothing confirmed: C = 4, R == C, no 27 01).
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    out_is("in-flight timeout 5999 ms: nothing", co_tick(&s, 1000, 6999), CO_CMD_NONE, false, 0, false, false, false, 0);
    CHECK(co_busy(&s), "in-flight 5999: still busy");
    out_is("in-flight timeout 6000 ms: failure, C 4, settled", co_tick(&s, 1000, 7000), CO_CMD_NONE, false, 0, false, false,
           false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 4, "in-flight timeout: busy %d, C %u, want 4", co_busy(&s),
          (unsigned)co_current(&s));
    // Failure with a queued order: no 27 01; the queued select 5 starts at once from C = 4 (one Next).
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    out_is("failure with queue: queued select 5 arrives", co_radio(&s, CO_RADIO_SELECT, 5, 1100, 1100), CO_CMD_NONE, false, 0,
           false, false, false, 0);
    out_is("failure with queue: ATT failure, the queued order starts (one Next), no 27 01",
           co_att_ack(&s, false, 1000, 1500), CO_CMD_NEXT, false, 0, false, false, false, 1);
    CHECK(co_current(&s) == 5 && co_queue_len(&s) == 0 && co_busy(&s), "failure with queue: C %u, queue %u, busy %d",
          (unsigned)co_current(&s), co_queue_len(&s), co_busy(&s));

    // Ignore: a 'back' select within 500 ms after our 27 01 is ignored; the 27 01 is sent again with the current number and
    // the arriving command is answered at arrival (settled 0: it does not take an owed ACK of an earlier order).
    // Base: the phone moves to 3 by itself at 1000 ms (27 01 number 3).
    co_init(&s, 10);
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore delta 0: ignored, 27 01 number 3 again", co_radio(&s, CO_RADIO_SELECT, 2, 0, 1000), CO_CMD_NONE, true, 3,
           true, false, true, 0);
    CHECK(!co_busy(&s), "ignore delta 0: not busy");
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore delta 210: ignored", co_radio(&s, CO_RADIO_SELECT, 2, 0, 1210), CO_CMD_NONE, true, 3, true, false, true, 0);
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore delta 500 (inclusive): ignored", co_radio(&s, CO_RADIO_SELECT, 2, 0, 1500), CO_CMD_NONE, true, 3, true,
           false, true, 0);
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore delta 501: executed (one Previous)", co_radio(&s, CO_RADIO_SELECT, 2, 1000, 1501), CO_CMD_PREV, false, 0,
           false, false, false, 0);
    // At most one ignore per 27 01: the second back select of the same 27 01 (at 300 ms) is executed.
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore: first back select at 210 ms ignored", co_radio(&s, CO_RADIO_SELECT, 2, 0, 1210), CO_CMD_NONE, true, 3,
           true, false, true, 0);
    out_is("ignore: second back select for the same 27 01 executed", co_radio(&s, CO_RADIO_SELECT, 2, 1000, 1300),
           CO_CMD_PREV, false, 0, false, false, false, 0);
    // A forward select at 210 ms is not ignored.
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore: forward select at 210 ms executed (one Next)", co_radio(&s, CO_RADIO_SELECT, 4, 1000, 1210),
           CO_CMD_NEXT, false, 0, false, false, false, 0);
    // Same number at 210 ms: answered at arrival, not an ignore.
    co_reset(&s, 2);
    co_title(&s, 0, 1000);
    out_is("ignore: same number at 210 ms: answered at arrival", co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1210), CO_CMD_NONE,
           false, 0, false, false, true, 0);
    // Without a 27 01 known (after co_reset) a back select is executed at once.
    co_reset(&s, 2);
    out_is("ignore: no 27 01 known: back select executed", co_radio(&s, CO_RADIO_SELECT, 1, 1000, 1210), CO_CMD_PREV, false,
           0, false, false, false, 0);
    // Wrap-safe window: 27 01 at 0xFFFFFFF0 ms, the back select at 0x10 ms (delta 32): ignored.
    co_reset(&s, 2);
    co_title(&s, 0, 0xFFFFFFF0u);
    out_is("ignore: wrap, delta 32 ms: ignored", co_radio(&s, CO_RADIO_SELECT, 2, 0, 0x10u), CO_CMD_NONE, true, 3, true, false,
           true, 0);

    // Ignore while an order runs (owner rule, round 3): an order with no title expected runs (START at 4000 ms: one Previous
    // in flight); a phone-side title sends 27 01 with C = 5 at 2000 ms; a back select 200 ms later (C = 5, select 4) is
    // ignored even though an order runs; nothing is queued; the running order completes without a 27 01 (R == C).
    setup4(&s);
    out_is("ignore while busy: START pos 4000 (one Previous, no titles)", co_radio(&s, CO_RADIO_START, 0, 4000, 1000),
           CO_CMD_PREV, false, 0, false, false, false, 0);
    out_is("ignore while busy: phone-side title sends 27 01 number 5", co_title(&s, 4000, 2000), CO_CMD_NONE, true, 5, false,
           false, false, 0);
    out_is("ignore while busy: back select 200 ms after that 27 01 is ignored, answered at arrival, no 27 01 while the order runs",
           co_radio(&s, CO_RADIO_SELECT, 4, 0, 2200), CO_CMD_NONE, false, 0, true, false, true, 0);
    CHECK(co_queue_len(&s) == 0 && co_busy(&s), "ignore while busy: queue %u, busy %d", co_queue_len(&s), co_busy(&s));
    out_is("ignore while busy: the START completes, no 27 01 (R == C)", co_att_ack(&s, true, 4000, 2500), CO_CMD_NONE, false, 0,
           false, false, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 5 && co_known_by_radio(&s) == 5, "ignore while busy done: busy %d, C %u, R %u",
          co_busy(&s), (unsigned)co_current(&s), (unsigned)co_known_by_radio(&s));

    // Same number while the first select's order runs (owner rule, round 3): select 3 runs (C = target 3); a repeated select 3
    // is a no-op against C: answered at arrival, nothing queued, nothing sent.
    setup4(&s);
    out_is("same number while running: select 3 (one Previous)", co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000), CO_CMD_PREV,
           false, 0, false, false, false, 0);
    out_is("same number while running: repeated select 3 answered at arrival, nothing sent",
           co_radio(&s, CO_RADIO_SELECT, 3, 1100, 1100), CO_CMD_NONE, false, 0, false, false, true, 0);
    CHECK(co_queue_len(&s) == 0 && co_busy(&s) && co_expected_titles(&s) == 1,
          "same number while running: queue %u, busy %d, titles %u", co_queue_len(&s), co_busy(&s), co_expected_titles(&s));
    out_is("same number while running: ack of the Previous", co_att_ack(&s, true, 1000, 1600), CO_CMD_NONE, false, 0, false,
           false, false, 0);
    out_is("same number while running: title, 27 01 number 3 once", co_title(&s, 1000, 1700), CO_CMD_NONE, true, 3, false,
           false, false, 1);

    // NEXT base is the radio number (round 3): R = 5 (the radio holds 5); a select of 4 runs (C = 4, radio number 4); a NEXT
    // arriving meanwhile has n = 5 (taken at arrival) and is queued; after the select's order one Next goes to 5 (not 6, not
    // two); the queue then empties and R == C == 5, so no 27 01.
    co_init(&s, 10);
    co_reset(&s, 5);
    CHECK(co_radio_number(&s) == 5, "NEXT base: radio number after reset %u, want 5", (unsigned)co_radio_number(&s));
    out_is("NEXT base: select 4 (one Previous)", co_radio(&s, CO_RADIO_SELECT, 4, 1000, 1000), CO_CMD_PREV, false, 0, false,
           false, false, 0);
    CHECK(co_radio_number(&s) == 4 && co_current(&s) == 4, "NEXT base: radio number %u, C %u, want 4 and 4",
          (unsigned)co_radio_number(&s), (unsigned)co_current(&s));
    out_is("NEXT base: NEXT arrives meanwhile, queued (n = 5)", co_radio(&s, CO_RADIO_NEXT, 0, 1000, 1100), CO_CMD_NONE, false, 0,
           false, false, false, 0);
    CHECK(co_queue_len(&s) == 1, "NEXT base: queue %u, want 1", co_queue_len(&s));
    out_is("NEXT base: ack of the Previous, waiting for its title", co_att_ack(&s, true, 1000, 1500), CO_CMD_NONE, false, 0,
           false, false, false, 0);
    out_is("NEXT base: select's title: queued NEXT starts, one Next (4 -> 5), no 27 01", co_title(&s, 1000, 1600), CO_CMD_NEXT,
           false, 0, false, false, false, 1);
    CHECK(co_current(&s) == 5 && co_queue_len(&s) == 0, "NEXT base: C %u, queue %u, want 5 and 0", (unsigned)co_current(&s),
          co_queue_len(&s));
    out_is("NEXT base: ack of the Next, waiting for its title", co_att_ack(&s, true, 1000, 1700), CO_CMD_NONE, false, 0, false,
           false, false, 0);
    out_is("NEXT base: NEXT's title: R == C == 5, no 27 01, settled", co_title(&s, 1000, 1800), CO_CMD_NONE, false, 0, false,
           false, false, 1);
    CHECK(!co_busy(&s) && co_known_by_radio(&s) == 5, "NEXT base done: busy %d, R %u, want 5", co_busy(&s),
          (unsigned)co_known_by_radio(&s));

    // co_reset (phone disconnect) returns the settled count: the running order (1) and the queued commands (2) get their final
    // ACK now; everything is cleared; C = R = 7; no 27 01.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    co_radio(&s, CO_RADIO_SELECT, 5, 1100, 1100);
    co_radio(&s, CO_RADIO_SELECT, 6, 1200, 1200);
    co_out_t r = co_reset(&s, 7);
    out_is("co_reset with an order running and two queued: settled 3, no 27 01", r, CO_CMD_NONE, false, 0, false, false, false,
           3);
    CHECK(!co_busy(&s) && co_queue_len(&s) == 0 && co_expected_titles(&s) == 0, "co_reset: busy %d, queue %u, titles %u",
          co_busy(&s), co_queue_len(&s), co_expected_titles(&s));
    CHECK(co_current(&s) == 7 && co_known_by_radio(&s) == 7 && co_radio_number(&s) == 7, "co_reset: C %u, R %u, radio %u",
          (unsigned)co_current(&s), (unsigned)co_known_by_radio(&s), (unsigned)co_radio_number(&s));
    out_is("co_reset idle: settled 0", co_reset(&s, 7), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("co_reset: no ignore window after reset (no 27 01 known)", co_radio(&s, CO_RADIO_SELECT, 6, 1000, 1000), CO_CMD_PREV,
           false, 0, false, false, false, 0);

    // Replay 1 of ble-190311 (12.12.2026): total 10, the radio knows 4.
    co_init(&s, 10);
    co_reset(&s, 4);
    out_is("replay 1: 71578 START pos 5000: one Previous", co_radio(&s, CO_RADIO_START, 0, 5000, 71578), CO_CMD_PREV, false,
           0, false, false, false, 0);
    out_is("replay 1: 72200 ack: settled, no 27 01", co_att_ack(&s, true, 5000, 72200), CO_CMD_NONE, false, 0, false, false,
           false, 1);
    out_is("replay 1: 74908 SELECT 3 pos 2700: one Previous (diff -1)", co_radio(&s, CO_RADIO_SELECT, 3, 2700, 74908),
           CO_CMD_PREV, false, 0, false, false, false, 0);
    out_is("replay 1: 75548 ack: waiting for the title", co_att_ack(&s, true, 2700, 75548), CO_CMD_NONE, false, 0, false,
           false, false, 0);
    out_is("replay 1: 77348 title: 27 01 number 3 once", co_title(&s, 2700, 77348), CO_CMD_NONE, true, 3, false, false, false,
           1);
    out_is("replay 1: 77563 SELECT 2 (215 ms after 27 01): ignored, 27 01 number 3 again, answered at arrival",
           co_radio(&s, CO_RADIO_SELECT, 2, 0, 77563), CO_CMD_NONE, true, 3, true, false, true, 0);
    CHECK(!co_busy(&s) && co_current(&s) == 3, "replay 1 end: busy %d, C %u (want 3)", co_busy(&s),
          (unsigned)co_current(&s));

    // Replay 2 of ble-190311: total 10, the radio knows 4. The ACK time of the START (454311) is not in the brief: 456000
    // is an assumption (the phone answers after 0.6-1.8 s, IPICO-191), to be confirmed.
    co_init(&s, 10);
    co_reset(&s, 4);
    out_is("replay 2: 454311 START pos 5000: one Previous", co_radio(&s, CO_RADIO_START, 0, 5000, 454311), CO_CMD_PREV, false,
           0, false, false, false, 0);
    out_is("replay 2: ack of the START (assumed 456000)", co_att_ack(&s, true, 5000, 456000), CO_CMD_NONE, false, 0, false,
           false, false, 1);
    out_is("replay 2: 457707 SELECT 3 pos 3400: one Previous", co_radio(&s, CO_RADIO_SELECT, 3, 3400, 457707), CO_CMD_PREV,
           false, 0, false, false, false, 0);
    out_is("replay 2: 458202 ack: waiting for the title", co_att_ack(&s, true, 3400, 458202), CO_CMD_NONE, false, 0, false,
           false, false, 0);
    out_is("replay 2: 459249 title: 27 01 number 3 once", co_title(&s, 3400, 459249), CO_CMD_NONE, true, 3, false, false, false,
           1);
    CHECK(!co_busy(&s) && co_current(&s) == 3, "replay 2 end: busy %d, C %u (want 3)", co_busy(&s),
          (unsigned)co_current(&s));

    // T taken at ARRIVAL (round 3): a START queued while an order runs; a phone-side switch 100 ms before its arrival; the
    // order starts 3 s later and must use T = 1 (not the T at its start, which would be 0).
    //   t=1000 START pos 4000 (one Previous, no titles, running); t=2800 phone-side title: C 4 -> 5, 27 01 number 5;
    //   t=2900 START pos 1000 arrives: queued, T = 1 stored; t=5900 the first order's ACK: the queued START starts with T = 1:
    //   one Previous to the target 4; t=6000 its ACK; t=6100 its title: one 27 01 number 4 (R = 5 != C = 4).
    setup4(&s);
    out_is("T at arrival: START pos 4000 runs (one Previous)", co_radio(&s, CO_RADIO_START, 0, 4000, 1000), CO_CMD_PREV, false,
           0, false, false, false, 0);
    out_is("T at arrival: phone-side title at 2800 ms: 27 01 number 5", co_title(&s, 4000, 2800), CO_CMD_NONE, true, 5, false,
           false, false, 0);
    out_is("T at arrival: START pos 1000 arrives 100 ms later: queued", co_radio(&s, CO_RADIO_START, 0, 1000, 2900),
           CO_CMD_NONE, false, 0, false, false, false, 0);
    CHECK(co_queue_len(&s) == 1, "T at arrival: queue %u, want 1", co_queue_len(&s));
    out_is("T at arrival: first order's ACK at 5900 ms: queued START starts with T = 1 (one Previous)",
           co_att_ack(&s, true, 1000, 5900), CO_CMD_PREV, false, 0, false, false, false, 1);
    CHECK(co_current(&s) == 4 && co_expected_titles(&s) == 1, "T at arrival: C %u (want 4), titles %u (want 1)",
          (unsigned)co_current(&s), co_expected_titles(&s));
    out_is("T at arrival: the started Previous acknowledged at 6000 ms, waiting for its title",
           co_att_ack(&s, true, 1000, 6000), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("T at arrival: title at 6100 ms: one 27 01 number 4 once", co_title(&s, 1000, 6100), CO_CMD_NONE, true, 4, false,
           false, false, 1);

    // Same number as C while an order runs but NOT the last queued target (round 3 review): C = 5, select 4 runs (target 4),
    // select 7 is queued (last queued target 7), then select 4 arrives. Its comparison is against the last queued target 7
    // (diff -3), not against C = 4: it is queued, not a no-op. When its turn comes (C = 7) it plans 3 Previous (pos 1000).
    co_init(&s, 10);
    co_reset(&s, 5);
    out_is("review: select 4 runs (one Previous)", co_radio(&s, CO_RADIO_SELECT, 4, 1000, 1000), CO_CMD_PREV, false, 0, false,
           false, false, 0);
    out_is("review: select 7 queued (last queued target 7)", co_radio(&s, CO_RADIO_SELECT, 7, 1100, 1100), CO_CMD_NONE, false, 0,
           false, false, false, 0);
    out_is("review: select 4 arrives: queued, not a no-op (diff -3 against the last queued target 7)",
           co_radio(&s, CO_RADIO_SELECT, 4, 1200, 1200), CO_CMD_NONE, false, 0, false, false, false, 0);
    CHECK(co_queue_len(&s) == 2, "review: queue %u, want 2", co_queue_len(&s));
    out_is("review: first order acknowledged, waiting for its title", co_att_ack(&s, true, 1000, 1500), CO_CMD_NONE, false, 0,
           false, false, false, 0);
    out_is("review: first order's title: select 7 starts (3 Next from 4), settled 1, no 27 01",
           co_title(&s, 1000, 1600), CO_CMD_NEXT, false, 0, false, false, false, 1);
    out_is("review: select 7: ack 1 -> second Next", co_att_ack(&s, true, 1000, 1700), CO_CMD_NEXT, false, 0, false, false, false,
           0);
    out_is("review: select 7: ack 2 -> third Next", co_att_ack(&s, true, 1000, 1800), CO_CMD_NEXT, false, 0, false, false, false,
           0);
    out_is("review: select 7: ack 3 -> waiting for titles", co_att_ack(&s, true, 1000, 1900), CO_CMD_NONE, false, 0, false,
           false, false, 0);
    out_is("review: select 7: title 1", co_title(&s, 1000, 2000), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("review: select 7: title 2", co_title(&s, 1000, 2100), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("review: select 7: title 3 completes it, queued select 4 starts (3 Previous from 7), settled 1, no 27 01",
           co_title(&s, 1000, 2200), CO_CMD_PREV, false, 0, false, false, false, 1);
    CHECK(co_current(&s) == 4 && co_queue_len(&s) == 0, "review: C %u (want 4), queue %u (want 0)", (unsigned)co_current(&s),
          co_queue_len(&s));
    out_is("review: select 4: ack 1 -> second Previous", co_att_ack(&s, true, 1000, 2300), CO_CMD_PREV, false, 0, false, false,
           false, 0);
    out_is("review: select 4: ack 2 -> third Previous", co_att_ack(&s, true, 1000, 2400), CO_CMD_PREV, false, 0, false, false,
           false, 0);
    out_is("review: select 4: ack 3 -> waiting for titles", co_att_ack(&s, true, 1000, 2500), CO_CMD_NONE, false, 0, false,
           false, false, 0);
    out_is("review: select 4: title 1", co_title(&s, 1000, 2600), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("review: select 4: title 2", co_title(&s, 1000, 2700), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("review: select 4: title 3: 27 01 number 4 once, settled", co_title(&s, 1000, 2800), CO_CMD_NONE, true, 4, false,
           false, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 4, "review done: busy %d, C %u (want 4)", co_busy(&s), (unsigned)co_current(&s));

    // Same number as the LAST queued target while the queue is non-empty: a no-op with ack_arrival, nothing queued.
    co_init(&s, 10);
    co_reset(&s, 5);
    out_is("review 2: select 4 runs (one Previous)", co_radio(&s, CO_RADIO_SELECT, 4, 1000, 1000), CO_CMD_PREV, false, 0, false,
           false, false, 0);
    out_is("review 2: select 7 queued (last queued target 7)", co_radio(&s, CO_RADIO_SELECT, 7, 1100, 1100), CO_CMD_NONE, false,
           0, false, false, false, 0);
    out_is("review 2: select 7 again: equal to the last queued target: ack at arrival, nothing queued",
           co_radio(&s, CO_RADIO_SELECT, 7, 1200, 1200), CO_CMD_NONE, false, 0, false, false, true, 0);
    CHECK(co_queue_len(&s) == 1, "review 2: queue %u, want 1", co_queue_len(&s));

    // Replies after a no-op arrival never send a 27 01 (R == C); a START with no switch at pos 1000 while idle is a no-op.
    setup4(&s);
    out_is("no-op at arrival: nothing sent, no 27 01", co_radio(&s, CO_RADIO_START, 0, 1000, 1000), CO_CMD_NONE, false, 0,
           false, false, true, 0);

    // Defect 1 (senior, PR #39): a late ATT answer of an earlier order must not count for the next order. Order A (select 3)
    // times out at 7000 ms (failure, C back to 4, no 27 01); order B (select 2, two Previous from 4) is written at 7100 ms.
    // A's late answer (A's generation) arrives at 7200 ms: it must be ignored, B still waits for its own answer. Then B's own
    // answer sends B's second Previous.
    setup4(&s);
    out_is("stale: order A select 3 (one Previous)", co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000), CO_CMD_PREV, false, 0, false,
           false, false, 0);
    const uint32_t gA = co_inflight_gen(&s);
    out_is("stale: A times out at 7000 ms (failure, nothing confirmed)", co_tick(&s, 1000, 7000), CO_CMD_NONE, false, 0, false,
           false, false, 1);
    out_is("stale: order B select 2 (two Previous from C 4)", co_radio(&s, CO_RADIO_SELECT, 2, 1000, 7100), CO_CMD_PREV, false, 0,
           false, false, false, 0);
    const uint32_t gB = co_inflight_gen(&s);
    CHECK(gB != gA, "stale: B's generation %u must differ from A's %u", gB, gA);
    out_is("stale: A's late answer (A's generation) is ignored, nothing sent",
           co_att_ack_gen(&s, true, gA, 1000, 7200), CO_CMD_NONE, false, 0, false, false, false, 0);
    CHECK(co_busy(&s) && co_inflight_gen(&s) == gB, "stale: B still waits for its own answer (gen %u, want %u)",
          co_inflight_gen(&s), gB);
    out_is("stale: B's own answer sends B's second Previous", co_att_ack_gen(&s, true, gB, 1000, 7300), CO_CMD_PREV, false, 0,
           false, false, false, 0);

    // Defect 1, timer (senior, PR #39): the 6 s ATT timer of a queued command starts when it is really written (when its order
    // starts at 3000 ms), not at its arrival (1100 ms). A's answer at 1500 ms, A's title at 3000 ms: B (select 5, two Next from
    // C 3) starts and is written at 3000 ms. At 8999 ms nothing (5999 ms after the write); at 9000 ms it is a failure.
    setup4(&s);
    out_is("timer: A select 3 (one Previous)", co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000), CO_CMD_PREV, false, 0, false, false,
           false, 0);
    out_is("timer: B select 5 queued at 1100 ms", co_radio(&s, CO_RADIO_SELECT, 5, 1100, 1100), CO_CMD_NONE, false, 0, false,
           false, false, 0);
    out_is("timer: A answered at 1500 ms, waiting for its title", co_att_ack(&s, true, 1000, 1500), CO_CMD_NONE, false, 0, false,
           false, false, 0);
    out_is("timer: A's title at 3000 ms: B starts, first Next written at 3000 ms", co_title(&s, 1000, 3000), CO_CMD_NEXT, false,
           0, false, false, false, 1);
    out_is("timer: 8999 ms: nothing (5999 ms after B's write)", co_tick(&s, 1000, 8999), CO_CMD_NONE, false, 0, false, false,
           false, 0);
    CHECK(co_busy(&s), "timer: still busy at 8999 ms");
    out_is("timer: 9000 ms: B's first command is a failure: C back to 3, 27 01 number 3 once",
           co_tick(&s, 1000, 9000), CO_CMD_NONE, true, 3, false, false, false, 1);
    CHECK(!co_busy(&s) && co_current(&s) == 3, "timer: busy %d, C %u (want 3)", co_busy(&s), (unsigned)co_current(&s));

    // Defect 2 (senior, PR #39): a phone-side switch during an order is kept when the order fails. START at 4000 ms (one
    // Previous, no titles, C 4); the phone moves on to 5 by itself at 2000 ms (27 01 number 5); the Previous fails at 2500 ms
    // (nothing confirmed). C must stay 5 (the switch is real), R is 5, so no 27 01 at the end.
    setup4(&s);
    out_is("keep switch: START pos 4000 (one Previous, no titles)", co_radio(&s, CO_RADIO_START, 0, 4000, 1000), CO_CMD_PREV,
           false, 0, false, false, false, 0);
    out_is("keep switch: phone-side title at 2000 ms: 27 01 number 5", co_title(&s, 4000, 2000), CO_CMD_NONE, true, 5, false,
           false, false, 0);
    out_is("keep switch: the Previous fails at 2500 ms: C stays 5, no 27 01, settled",
           co_att_ack(&s, false, 4000, 2500), CO_CMD_NONE, false, 0, false, false, false, 1);
    CHECK(co_current(&s) == 5 && co_known_by_radio(&s) == 5 && !co_busy(&s), "keep switch: C %u (want 5), R %u (want 5), busy %d",
          (unsigned)co_current(&s), (unsigned)co_known_by_radio(&s), co_busy(&s));

    // Defect 3 (senior, PR #39): an ignored back select while an order runs sends no 27 01 and does not change R; the
    // arriving command is still answered (ack_arrival). START at 900 ms (one Previous, no titles); the phone moves on to 5 at
    // 1000 ms (27 01 number 5, R 5); a back select 4 at 1200 ms (C 5, 200 ms after that 27 01) is ignored, nothing queued.
    // The START answer at 1300 ms completes the order with no 27 01 (R == C).
    setup4(&s);
    out_is("ignore busy: START pos 4000 (one Previous, no titles)", co_radio(&s, CO_RADIO_START, 0, 4000, 900), CO_CMD_PREV,
           false, 0, false, false, false, 0);
    out_is("ignore busy: phone-side title at 1000 ms: 27 01 number 5", co_title(&s, 4000, 1000), CO_CMD_NONE, true, 5, false,
           false, false, 0);
    out_is("ignore busy: back select 4 at 1200 ms ignored, answered at arrival, no 27 01 while the order runs",
           co_radio(&s, CO_RADIO_SELECT, 4, 0, 1200), CO_CMD_NONE, false, 0, true, false, true, 0);
    CHECK(co_known_by_radio(&s) == 5 && co_queue_len(&s) == 0 && co_busy(&s),
          "ignore busy: R %u (want 5), queue %u (want 0), busy %d", (unsigned)co_known_by_radio(&s), co_queue_len(&s),
          co_busy(&s));
    out_is("ignore busy: the START answered at 1300 ms completes, no 27 01 (R == C)", co_att_ack(&s, true, 4000, 1300),
           CO_CMD_NONE, false, 0, false, false, false, 1);

    // Regression (no order running): an ignored back select sends the 27 01 again with the number on the phone (unchanged).
    setup4(&s);
    out_is("idle ignore: phone-side title at 1000 ms: 27 01 number 5", co_title(&s, 0, 1000), CO_CMD_NONE, true, 5, false, false,
           false, 0);
    out_is("idle ignore: back select 4 at 1200 ms: ignored, 27 01 number 5 again, answered at arrival",
           co_radio(&s, CO_RADIO_SELECT, 4, 0, 1200), CO_CMD_NONE, true, 5, true, false, true, 0);

    // IPICO-206: a select outside the list (10 tracks: 0..9) is ignored: no AMS command, no 27 01, the numbers stay; the
    // radio gets its one final ACK at arrival. Not the 'back select' case, so no 'ignored' flag (and no log line for it).
    static const uint32_t outside[] = {10, 11, 50, 0x80000000u, 0xFFFFFFFFu};
    for (size_t i = 0; i < sizeof outside / sizeof outside[0]; i++) {
        char name[64];
        snprintf(name, sizeof name, "select %lu of 10, idle: nothing planned", (unsigned long)outside[i]);
        setup4(&s);
        out_is(name, co_radio(&s, CO_RADIO_SELECT, outside[i], 4000, 1000), CO_CMD_NONE, false, 0, false, false, true, 0);
        CHECK(!co_busy(&s) && co_queue_len(&s) == 0 && co_expected_titles(&s) == 0 && co_current(&s) == 4 &&
                  co_known_by_radio(&s) == 4 && co_radio_number(&s) == 4,
              "%s: busy %d, queue %u, titles %u, C %u, R %u, RN %u (want 0 0 0 4 4 4)", name, co_busy(&s), co_queue_len(&s),
              co_expected_titles(&s), (unsigned)co_current(&s), (unsigned)co_known_by_radio(&s),
              (unsigned)co_radio_number(&s));
        out_is("after it, Next goes on from 4: one AMS Next", co_radio(&s, CO_RADIO_NEXT, 0, 1000, 2000), CO_CMD_NEXT, false,
               0, false, false, false, 0);
        CHECK(co_current(&s) == 5 && co_expected_titles(&s) == 1, "Next after %lu: C %u, titles %u (want 5 1)",
              (unsigned long)outside[i], (unsigned)co_current(&s), co_expected_titles(&s));
    }

    // The last number of the list is still a select: 9 is 5 tracks forward from 4.
    setup4(&s);
    out_is("select 9 of 10: planned", co_radio(&s, CO_RADIO_SELECT, 9, 0, 1000), CO_CMD_NEXT, false, 0, false, false, false, 0);
    CHECK(co_current(&s) == 9 && co_expected_titles(&s) == 5, "select 9: C %u, titles %u (want 9 5)",
          (unsigned)co_current(&s), co_expected_titles(&s));

    // While an order runs: not queued, answered at arrival, the running order goes on and ends on its own target.
    setup4(&s);
    out_is("select 5: one Next", co_radio(&s, CO_RADIO_SELECT, 5, 0, 1000), CO_CMD_NEXT, false, 0, false, false, false, 0);
    out_is("select 50 while the order runs: answered at arrival, not queued", co_radio(&s, CO_RADIO_SELECT, 50, 0, 1100),
           CO_CMD_NONE, false, 0, false, false, true, 0);
    CHECK(co_queue_len(&s) == 0 && co_busy(&s) && co_current(&s) == 5 && co_radio_number(&s) == 5,
          "busy: queue %u, busy %d, C %u, RN %u (want 0 1 5 5)", co_queue_len(&s), co_busy(&s), (unsigned)co_current(&s),
          (unsigned)co_radio_number(&s));
    out_is("busy: ack of the Next", co_att_ack(&s, true, 0, 1200), CO_CMD_NONE, false, 0, false, false, false, 0);
    out_is("busy: title: 27 01 number 5, one settled", co_title(&s, 0, 1300), CO_CMD_NONE, true, 5, false, false, false, 1);
    CHECK(!co_busy(&s), "busy: the order is complete");

    if (!failures) printf("OK: all car_order tests passed\n");
    return failures ? 1 : 0;
}
