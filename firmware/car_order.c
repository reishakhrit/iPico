// Car order state machine (IPICO-191 / IPICO-192, round 3): see car_order.h for the rules. Pure: no hardware, no log.
#include "car_order.h"

#include <string.h>

#include "ams.h"

static co_out_t no_out(void) {
    co_out_t o;
    memset(&o, 0, sizeof o);
    return o;
}

// Track number moved by step (cyclic over the fake list; a list of 0 or 1 track gives 0).
static uint32_t step_track(const car_order_t *s, uint32_t from, int64_t step) {
    int64_t n = (int64_t)from + step;
    if (s->total) {
        n %= (int64_t)s->total;
        if (n < 0) n += (int64_t)s->total;
    } else if (n < 0) {
        n = 0;
    }
    return (uint32_t)n;
}

// Signed difference from C to n: cyclic for the fake list (last -> 0 is +1, 0 -> last is -1), otherwise plain.
static int32_t cyc_diff(const car_order_t *s, uint32_t from, uint32_t n) {
    if (s->total > 1) {
        const uint32_t last = s->total - 1;
        if (n == from + 1 || (from == last && n == 0)) return 1;
        if (from == n + 1 || (from == 0 && n == last)) return -1;
    }
    return (int32_t)n - (int32_t)from;
}

// The number a new order is planned against: the target of the last queued order, or C when nothing is queued (IPICO-191 r3).
static uint32_t arrival_base(const car_order_t *s) {
    return s->qn ? s->tail : s->C;
}

// Phone-side switches whose time is less than CO_T_WINDOW_MS ago (strict, wrap-safe): T.
static uint32_t switches_recent(const car_order_t *s, uint32_t now) {
    uint32_t t = 0;
    for (uint8_t i = 0; i < s->sw_n; i++)
        if ((uint32_t)(now - s->sw_ms[i]) < CO_T_WINDOW_MS) t++;
    return t;
}

static void note_switch(car_order_t *s, uint32_t now) {
    s->sw_ms[s->sw_next] = now;
    s->sw_next = (uint8_t)((s->sw_next + 1) % CO_SWITCH_KEEP);
    if (s->sw_n < CO_SWITCH_KEEP) s->sw_n++;
}

// A real 27 01 with the number on the phone: R and RN follow it and the 500 ms window starts.
static void send_27(car_order_t *s, uint32_t now, co_out_t *o) {
    o->send_27_01 = true;
    o->number = s->C;
    s->R = s->C;
    s->RN = s->C;
    s->have27 = true;
    s->last27_ms = now;
    s->ignored = false;
}

// Plans an order (START: back t steps; select n) and writes its first command. The order's C is its target.
static void begin(car_order_t *s, bool start, uint32_t n, uint32_t t, uint32_t pos, uint32_t now, co_out_t *o) {
    ams_plan_dir_t dir = AMS_PLAN_NONE;
    int cnt;
    uint32_t target, titles;
    s->C0 = s->C;
    s->sw_in_order = 0;
    if (start) {
        cnt = ams_cmd_plan(AMS_RADIO_START, 0, t, pos, &dir);
        target = step_track(s, s->C, -(int64_t)t);
        titles = t;
        s->prefix = pos >= AMS_RESTART_FROM_MS ? 1 : 0;
    } else {
        const int32_t diff = cyc_diff(s, s->C, n);
        cnt = ams_cmd_plan(AMS_RADIO_GOTO, diff, 0, pos, &dir);
        target = n;
        titles = diff < 0 ? (uint32_t)(-diff) : (uint32_t)diff;
        s->prefix = (diff < 0 && pos >= AMS_RESTART_FROM_MS) ? 1 : 0;
    }
    s->C = target;
    s->active = true;
    s->titles = titles;
    s->cmds_left = 0;
    s->in_flight = false;
    s->confirmed = 0;
    if (cnt > 0 && dir != AMS_PLAN_NONE) {
        s->cmd = dir == AMS_PLAN_NEXT ? CO_CMD_NEXT : CO_CMD_PREV;
        s->cmds_left = (uint8_t)(cnt - 1);
        s->in_flight = true;
        s->in_written = false;
        s->in_gen = ++s->wseq;
        s->cmd_sent_ms = now;
        o->send = s->cmd;
    }
}

// The current order is complete (no command in flight or waiting, no title expected). It is settled, the queue goes on (no
// 27 01 for this order), and when nothing is queued and R != C one 27 01 with C is sent. The first completion is the arrival's
// own when 'arrival' is set (its ACK is answered at once); every other completed order is settled (oldest first).
static void advance(car_order_t *s, uint32_t pos, uint32_t now, co_out_t *o, bool arrival) {
    while (s->active && !s->in_flight && s->cmds_left == 0 && s->titles == 0) {
        s->active = false;
        if (arrival) {
            o->ack_arrival = true;
        } else {
            o->settled++;
        }
        arrival = false;
        if (s->qn == 0) break;
        const co_queued_t e = s->q[s->qhead];
        s->qhead = (uint8_t)((s->qhead + 1) % CO_QUEUE_MAX);
        s->qn--;
        begin(s, e.start, e.n, e.t, pos, now, o);
    }
    if (!s->active && s->R != s->C) send_27(s, now, o);
}

static void done_check(car_order_t *s, uint32_t pos, uint32_t now, co_out_t *o) {
    if (s->active && !s->in_flight && s->cmds_left == 0 && s->titles == 0) advance(s, pos, now, o, false);
}

// A failed order (ATT refusal or no ATT response in time): the remaining commands are not sent; C follows the confirmed
// commands only. Previous: back by the confirmed ones beyond the restart prefix. Next: forward by the confirmed ones.
static void fail_order(car_order_t *s, uint32_t pos, uint32_t now, co_out_t *o) {
    // the phone-side switches during the order are real moves of the phone: they stay (IPICO-191 review)
    const int64_t sw = (int64_t)s->sw_in_order;
    if (s->cmd == CO_CMD_NEXT) {
        s->C = step_track(s, s->C0, (int64_t)s->confirmed + sw);
    } else {
        const uint32_t beyond = s->confirmed > s->prefix ? s->confirmed - s->prefix : 0;
        s->C = step_track(s, s->C0, sw - (int64_t)beyond);
    }
    s->cmds_left = 0;
    s->in_flight = false;
    s->titles = 0;
    advance(s, pos, now, o, false);
}

void co_init(car_order_t *s, uint32_t total) {
    memset(s, 0, sizeof *s);
    s->total = total;
}

co_out_t co_reset(car_order_t *s, uint32_t current) {
    co_out_t o = no_out();
    o.settled = (uint8_t)((s->active ? 1 : 0) + s->qn);  // every order still owed its final ACK
    const uint32_t total = s->total;
    memset(s, 0, sizeof *s);
    s->total = total;
    s->C = current;
    s->tail = current;
    s->R = current;
    s->RN = current;
    return o;
}

co_out_t co_radio(car_order_t *s, co_radio_kind_t kind, uint32_t n, uint32_t pos_ms, uint32_t now_ms) {
    co_out_t o = no_out();
    const bool start = kind == CO_RADIO_START;
    if (kind == CO_RADIO_NEXT) n = step_track(s, s->RN, 1);  // the number the radio expects: RN + 1, taken at arrival
    const uint32_t t = start ? switches_recent(s, now_ms) : 0;  // T of a START, at its arrival
    const uint32_t base = arrival_base(s);
    if (kind == CO_RADIO_SELECT && n >= s->total) {  // outside the list: nothing is planned, only the final ACK (IPICO-206)
        o.ack_arrival = true;
        return o;
    }
    if (!start) {
        const int32_t diff = cyc_diff(s, base, n);
        if (diff < 0 && ams_ignore_back_select(diff, s->have27, now_ms, s->last27_ms, s->ignored)) {
            // not executed: 27 01 again with the number on the phone; the window does not restart
            s->ignored = true;
            o.ignored = true;
            o.ack_arrival = true;
            if (!s->active) {  // idle: the 27 01 again with the number on the phone; while an order runs it is not sent
                s->R = s->C;
                s->RN = s->C;
                o.send_27_01 = true;
                o.number = s->C;
            }
            return o;
        }
        s->RN = n;  // the radio's select: it now holds n
        if (s->active && n == base) {  // the same number as the last planned target while an order runs: a no-op
            o.ack_arrival = true;
            return o;
        }
    }
    if (!s->active && s->qn == 0) {
        begin(s, start, n, t, pos_ms, now_ms, &o);
        if (s->active && !s->in_flight && s->cmds_left == 0 && s->titles == 0) advance(s, pos_ms, now_ms, &o, true);
        return o;
    }
    if (s->qn >= CO_QUEUE_MAX) {
        o.dropped = true;
        o.ack_arrival = true;
        return o;
    }
    s->q[(s->qhead + s->qn) % CO_QUEUE_MAX] = (co_queued_t){start, n, t};
    s->qn++;
    s->tail = start ? step_track(s, base, -(int64_t)t) : n;  // the target this order will reach
    return o;
}

co_out_t co_att_ack(car_order_t *s, bool ok, uint32_t pos_ms, uint32_t now_ms) {
    co_out_t o = no_out();
    if (!s->active || !s->in_flight) return o;
    s->in_flight = false;
    if (!ok) {  // the phone refused: the rest of the order is cancelled
        fail_order(s, pos_ms, now_ms, &o);
        return o;
    }
    s->confirmed++;
    if (s->cmds_left > 0) {
        s->cmds_left--;
        s->in_flight = true;
        s->in_written = false;
        s->in_gen = ++s->wseq;
        s->cmd_sent_ms = now_ms;
        o.send = s->cmd;
        return o;
    }
    s->last_ack_ms = now_ms;
    done_check(s, pos_ms, now_ms, &o);
    return o;
}

co_out_t co_title(car_order_t *s, uint32_t pos_ms, uint32_t now_ms) {
    co_out_t o = no_out();
    if (s->active && s->titles > 0) {  // the title of one of our commands
        s->titles--;
        done_check(s, pos_ms, now_ms, &o);
        return o;
    }
    // a title with no command of ours: the phone moved on by itself
    s->C = step_track(s, s->C, 1);
    if (s->active) s->sw_in_order++;
    note_switch(s, now_ms);
    send_27(s, now_ms, &o);
    return o;
}

co_out_t co_tick(car_order_t *s, uint32_t pos_ms, uint32_t now_ms) {
    co_out_t o = no_out();
    if (!s->active) return o;
    if (s->in_flight) {
        if ((uint32_t)(now_ms - s->cmd_sent_ms) >= CO_ATT_WAIT_MS) {
            if (!s->in_written) o.unsent_gen = s->in_gen;  // never written: the caller removes it from its pending command
            fail_order(s, pos_ms, now_ms, &o);
        }
    } else if (s->cmds_left == 0 && s->titles > 0 && (uint32_t)(now_ms - s->last_ack_ms) >= CO_TITLE_WAIT_MS) {
        s->titles = 0;  // the title did not come: the order completes
        advance(s, pos_ms, now_ms, &o, false);
    }
    return o;
}

uint32_t co_current(const car_order_t *s) {
    return s->C;
}

uint32_t co_known_by_radio(const car_order_t *s) {
    return s->R;
}

uint32_t co_radio_number(const car_order_t *s) {
    return s->RN;
}

uint8_t co_queue_len(const car_order_t *s) {
    return s->qn;
}

uint8_t co_expected_titles(const car_order_t *s) {
    return (uint8_t)s->titles;
}

bool co_busy(const car_order_t *s) {
    return s->active;
}

uint32_t co_inflight_gen(const car_order_t *s) {
    return s->in_flight ? s->in_gen : 0;
}

// An ATT answer counts only for the command of its generation: a late answer of an earlier order is ignored (IPICO-191 review).
co_out_t co_att_ack_gen(car_order_t *s, bool ok, uint32_t gen, uint32_t pos_ms, uint32_t now_ms) {
    if (!s->in_flight || gen != s->in_gen) return no_out();
    return co_att_ack(s, ok, pos_ms, now_ms);
}

// The 6 s ATT timer starts at the real write (bt.c), not at the planning.
void co_written(car_order_t *s, uint32_t gen, uint32_t now_ms) {
    if (s->in_flight && gen == s->in_gen) {
        s->cmd_sent_ms = now_ms;
        s->in_written = true;
    }
}
