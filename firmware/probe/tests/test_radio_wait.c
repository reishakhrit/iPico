// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/radio_wait.c firmware/probe/tests/test_radio_wait.c
// IPICO-193 (IPICO-38 path): the radio wait of Toggle, Play and Pause, pure module radio_wait.c. Rules (radio_wait.h):
// send now only when no order runs, nothing waits in the order module and nothing waits here; otherwise wait in arrival
// order; drop when the wait of RADIO_WAIT_MAX (4) is full; flush the oldest only when the order module is idle and the
// link has no command pending.
#include <stdio.h>

#include "radio_wait.h"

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

// AMS remote command codes used by bt.c (ams.h): Play 0, Pause 1, Toggle 2.
#define CMD_PLAY 0
#define CMD_PAUSE 1
#define CMD_TOGGLE 2

int main(void) {
    radio_wait_t w = {0};
    rw_result_t r;

    // 1. Idle order, empty wait: the command is sent now and nothing is stored.
    r = rw_add(&w, CMD_TOGGLE, false, 0);
    CHECK(r == RW_SEND_NOW && w.n == 0, "idle: result %d, n %u (want SEND_NOW, 0)", (int)r, (unsigned)w.n);

    // 2. An order runs: the command waits.
    r = rw_add(&w, CMD_TOGGLE, true, 0);
    CHECK(r == RW_WAITING && w.n == 1 && w.cmd[0] == CMD_TOGGLE, "busy: result %d, n %u (want WAITING, 1)", (int)r,
          (unsigned)w.n);

    // 3. The order is not running but has a queued order: the command waits too.
    rw_clear(&w);
    r = rw_add(&w, CMD_PLAY, false, 1);
    CHECK(r == RW_WAITING && w.n == 1, "queued order: result %d, n %u (want WAITING, 1)", (int)r, (unsigned)w.n);

    // 4. Arrival order is kept: Toggle, Play, Pause while busy come out in that order.
    rw_clear(&w);
    CHECK(rw_add(&w, CMD_TOGGLE, true, 0) == RW_WAITING, "order: first add waits");
    CHECK(rw_add(&w, CMD_PLAY, true, 0) == RW_WAITING, "order: second add waits");
    CHECK(rw_add(&w, CMD_PAUSE, true, 0) == RW_WAITING, "order: third add waits");
    CHECK(w.n == 3, "order: n %u, want 3", (unsigned)w.n);
    CHECK(rw_pop(&w) == CMD_TOGGLE, "order: first out is Toggle");
    CHECK(rw_pop(&w) == CMD_PLAY, "order: second out is Play");
    CHECK(rw_pop(&w) == CMD_PAUSE, "order: third out is Pause");
    CHECK(w.n == 0, "order: n %u after three pops, want 0", (unsigned)w.n);

    // 5. Something already waits and the order is idle: the new command still waits behind it (no overtaking).
    rw_clear(&w);
    CHECK(rw_add(&w, CMD_PAUSE, true, 0) == RW_WAITING, "overtake: first waits");
    r = rw_add(&w, CMD_PLAY, false, 0);
    CHECK(r == RW_WAITING && w.n == 2, "overtake: idle order but a wait exists: result %d, n %u (want WAITING, 2)",
          (int)r, (unsigned)w.n);
    CHECK(rw_pop(&w) == CMD_PAUSE && rw_pop(&w) == CMD_PLAY, "overtake: order kept Pause then Play");

    // 6. The wait is full: the 4 commands wait, the 5th is dropped and nothing changes.
    rw_clear(&w);
    CHECK(rw_add(&w, CMD_TOGGLE, true, 0) == RW_WAITING, "full: 1 waits");
    CHECK(rw_add(&w, CMD_PLAY, true, 0) == RW_WAITING, "full: 2 waits");
    CHECK(rw_add(&w, CMD_PAUSE, true, 0) == RW_WAITING, "full: 3 waits");
    CHECK(rw_add(&w, CMD_TOGGLE, true, 0) == RW_WAITING, "full: 4 waits");
    CHECK(w.n == RADIO_WAIT_MAX, "full: n %u, want %u", (unsigned)w.n, (unsigned)RADIO_WAIT_MAX);
    r = rw_add(&w, CMD_PLAY, true, 0);
    CHECK(r == RW_DROPPED && w.n == RADIO_WAIT_MAX, "full: 5th result %d, n %u (want DROPPED, 4)", (int)r, (unsigned)w.n);
    r = rw_add(&w, CMD_PLAY, false, 0);  // even with the order idle, a full wait drops
    CHECK(r == RW_DROPPED && w.n == RADIO_WAIT_MAX, "full idle: result %d, n %u (want DROPPED, 4)", (int)r, (unsigned)w.n);
    CHECK(w.cmd[0] == CMD_TOGGLE && w.cmd[1] == CMD_PLAY && w.cmd[2] == CMD_PAUSE && w.cmd[3] == CMD_TOGGLE,
          "full: the four stored commands are unchanged");

    // 7. A pop makes room: the next add waits again.
    CHECK(rw_pop(&w) == CMD_TOGGLE, "room: oldest out is Toggle");
    r = rw_add(&w, CMD_PAUSE, true, 0);
    CHECK(r == RW_WAITING && w.n == RADIO_WAIT_MAX, "room: add after a pop result %d, n %u (want WAITING, 4)", (int)r,
          (unsigned)w.n);

    // 8. Flush rules: only when the order is idle, no queue, no link command pending, and something waits.
    rw_clear(&w);
    CHECK(!rw_can_flush(&w, false, 0, false), "flush: nothing waits, no flush");
    rw_add(&w, CMD_TOGGLE, true, 0);
    CHECK(!rw_can_flush(&w, true, 0, false), "flush: order busy, no flush");
    CHECK(!rw_can_flush(&w, false, 1, false), "flush: order queue not empty, no flush");
    CHECK(!rw_can_flush(&w, false, 0, true), "flush: a link command is pending or in flight, no flush");
    CHECK(rw_can_flush(&w, false, 0, false), "flush: idle order, no queue, no pending command: flush");

    // 9. Flush order with several waiting: pop returns the oldest, the rest stay in order.
    rw_clear(&w);
    rw_add(&w, CMD_PLAY, true, 0);
    rw_add(&w, CMD_PAUSE, true, 0);
    CHECK(rw_can_flush(&w, false, 0, false) && rw_pop(&w) == CMD_PLAY, "flush: oldest (Play) first");
    CHECK(rw_can_flush(&w, false, 0, false) && rw_pop(&w) == CMD_PAUSE, "flush: then Pause");
    CHECK(!rw_can_flush(&w, false, 0, false) && w.n == 0, "flush: empty wait, nothing to flush");

    // 10. Disconnect: rw_clear empties the wait; the next command with an idle order is sent now.
    rw_clear(&w);
    rw_add(&w, CMD_TOGGLE, true, 0);
    rw_add(&w, CMD_PLAY, true, 0);
    rw_clear(&w);
    CHECK(w.n == 0, "clear: n %u, want 0", (unsigned)w.n);
    r = rw_add(&w, CMD_TOGGLE, false, 0);
    CHECK(r == RW_SEND_NOW, "clear: idle add after clear result %d, want SEND_NOW", (int)r);

    if (!failures) printf("OK: all radio wait tests passed\n");
    return failures ? 1 : 0;
}
