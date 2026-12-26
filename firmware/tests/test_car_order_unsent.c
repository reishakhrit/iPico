// cc -std=c11 -Wall -Wextra -I firmware firmware/car_order.c firmware/ams.c firmware/tests/test_car_order_unsent.c
// IPICO-197 (owner, 14.12.2026): an order that fails by the 6 s timeout BEFORE its command is written must not leave that
// command in bt/bt_order.c pending_cmd. The seam is co_out_t.unsent_gen: the generation of the in-flight command that timed out
// before its write (0 = none). bt/bt_order.c clears its pending command only when that generation is the one it holds.
// A command already written is not affected. Other orders are not affected (their generations differ).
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

// Setup: total 10, the radio knows 4 (C = R = 4).
static void setup4(car_order_t *s) {
    co_init(s, 10);
    co_reset(s, 4);
}

int main(void) {
    car_order_t s;
    co_out_t o;

    // 1. Never written: the command is planned at 1000 ms, nothing is written. At 6999 ms nothing; at 7000 ms the order
    //    fails and the unsent command's generation is reported, so bt/bt_order.c removes it from pending_cmd.
    setup4(&s);
    o = co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    CHECK(o.send == CO_CMD_PREV, "unsent: select 3 sends one Previous, got %d", (int)o.send);
    const uint32_t gA = co_inflight_gen(&s);
    CHECK(gA != 0, "unsent: a command is in flight (gen %u)", gA);
    o = co_tick(&s, 1000, 6999);
    CHECK(o.unsent_gen == 0 && co_busy(&s), "unsent 5999 ms: unsent_gen %u (want 0), busy %d", o.unsent_gen, co_busy(&s));
    o = co_tick(&s, 1000, 7000);
    CHECK(o.unsent_gen == gA, "unsent 6000 ms: unsent_gen %u, want the command's gen %u", o.unsent_gen, gA);
    CHECK(!co_busy(&s) && co_current(&s) == 4, "unsent 6000 ms: busy %d, C %u (want 4)", co_busy(&s), (unsigned)co_current(&s));

    // 2. Written at 2000 ms, then no ATT response: a failure of a written command. unsent_gen is 0 (the phone got it).
    //    At 7999 ms (5999 ms after the write) nothing; at 8000 ms the failure, still unsent_gen 0.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    const uint32_t gW = co_inflight_gen(&s);
    co_written(&s, gW, 2000);
    o = co_tick(&s, 1000, 7999);
    CHECK(o.unsent_gen == 0 && co_busy(&s), "written 5999 ms after write: unsent_gen %u (want 0), busy %d", o.unsent_gen,
          co_busy(&s));
    o = co_tick(&s, 1000, 8000);
    CHECK(o.unsent_gen == 0, "written, ATT timeout: unsent_gen %u, want 0 (the command was written)", o.unsent_gen);
    CHECK(!co_busy(&s) && co_current(&s) == 4, "written, ATT timeout: busy %d, C %u (want 4)", co_busy(&s),
          (unsigned)co_current(&s));

    // 3. Written, then a refusal (ATT error) at 2500 ms: a failure of a written command, unsent_gen stays 0.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    const uint32_t gR = co_inflight_gen(&s);
    co_written(&s, gR, 1000);
    o = co_att_ack_gen(&s, false, gR, 1000, 2500);
    CHECK(o.unsent_gen == 0 && !co_busy(&s), "refusal after write: unsent_gen %u (want 0), busy %d", o.unsent_gen,
          co_busy(&s));

    // 4. Queued order behind an unsent command: the first order times out before its write, the queued select 5 starts in
    //    the same call (one Next) with a new generation. unsent_gen is the first order's command, not the new one.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    const uint32_t gQ1 = co_inflight_gen(&s);
    o = co_radio(&s, CO_RADIO_SELECT, 5, 1100, 1100);
    CHECK(o.send == CO_CMD_NONE && co_queue_len(&s) == 1, "queued: select 5 waits, queue %u", co_queue_len(&s));
    o = co_tick(&s, 1000, 7000);
    CHECK(o.unsent_gen == gQ1, "queued: unsent_gen %u, want the first order's gen %u", o.unsent_gen, gQ1);
    CHECK(o.send == CO_CMD_NEXT, "queued: the queued order starts with one Next, got %d", (int)o.send);
    const uint32_t gQ2 = co_inflight_gen(&s);
    CHECK(gQ2 != 0 && gQ2 != gQ1, "queued: the new command has its own gen (%u, first %u)", gQ2, gQ1);

    // 5. An earlier order was written and finished; the next order's command is unsent and times out. unsent_gen is the
    //    next order's generation, never the finished one.
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 3, 1000, 1000);
    const uint32_t gOld = co_inflight_gen(&s);
    co_written(&s, gOld, 1000);
    co_att_ack_gen(&s, true, gOld, 1000, 1200);
    co_title(&s, 1000, 1300);  // the title of the order: it completes
    CHECK(!co_busy(&s) && co_current(&s) == 3, "earlier order: busy %d, C %u (want 3)", co_busy(&s), (unsigned)co_current(&s));
    co_radio(&s, CO_RADIO_SELECT, 2, 1000, 2000);  // one Previous from C 3, not written
    const uint32_t gNew = co_inflight_gen(&s);
    CHECK(gNew != 0 && gNew != gOld, "next order: its gen %u differs from the finished %u", gNew, gOld);
    o = co_tick(&s, 1000, 8000);
    CHECK(o.unsent_gen == gNew, "next order unsent: unsent_gen %u, want %u", o.unsent_gen, gNew);

    // 6. No order running: a tick reports no unsent command.
    setup4(&s);
    o = co_tick(&s, 1000, 60000);
    CHECK(o.unsent_gen == 0 && !co_busy(&s), "idle tick: unsent_gen %u (want 0)", o.unsent_gen);

    // 7. Chained order (IPICO-193): select 2 from C 4 is two Previous commands. The first is written and acknowledged; the
    //    second is planned at the ACK (1200 ms) with its own generation and is never written. The timeout must report the
    //    second generation, not the first.
    setup4(&s);
    o = co_radio(&s, CO_RADIO_SELECT, 2, 1000, 1000);
    CHECK(o.send == CO_CMD_PREV, "chain: select 2 from 4 sends a Previous, got %d", (int)o.send);
    const uint32_t gC1 = co_inflight_gen(&s);
    co_written(&s, gC1, 1000);
    o = co_att_ack_gen(&s, true, gC1, 1000, 1200);
    CHECK(o.send == CO_CMD_PREV, "chain: the ACK of the first command sends the second Previous, got %d", (int)o.send);
    const uint32_t gC2 = co_inflight_gen(&s);
    CHECK(gC2 != 0 && gC2 != gC1, "chain: the second command has its own gen (%u, first %u)", gC2, gC1);
    // A stale write of the first generation does not mark the second as written (co_written checks the generation).
    co_written(&s, gC1, 1300);
    o = co_tick(&s, 1000, 7199);  // 5999 ms after the second command was planned
    CHECK(o.unsent_gen == 0 && co_busy(&s), "chain 5999 ms: unsent_gen %u (want 0), busy %d", o.unsent_gen, co_busy(&s));
    o = co_tick(&s, 1000, 7200);  // 6000 ms: the second command was never written
    CHECK(o.unsent_gen == gC2, "chain unsent: unsent_gen %u, want the second generation %u (first %u)", o.unsent_gen, gC2, gC1);
    CHECK(!co_busy(&s), "chain unsent: the order is over (busy %d)", co_busy(&s));

    // 8. Chained order, second command written: no unsent report at the timeout (the phone got it).
    setup4(&s);
    co_radio(&s, CO_RADIO_SELECT, 2, 1000, 1000);
    const uint32_t gD1 = co_inflight_gen(&s);
    co_written(&s, gD1, 1000);
    co_att_ack_gen(&s, true, gD1, 1000, 1200);
    const uint32_t gD2 = co_inflight_gen(&s);
    co_written(&s, gD2, 1300);
    o = co_tick(&s, 1000, 8300);  // 6000 ms after the second write
    CHECK(o.unsent_gen == 0, "chain written: unsent_gen %u, want 0 (the second command was written)", o.unsent_gen);
    CHECK(!co_busy(&s), "chain written: the order failed or ended (busy %d)", co_busy(&s));

    if (!failures) printf("OK: all car_order unsent tests passed\n");
    return failures ? 1 : 0;
}
