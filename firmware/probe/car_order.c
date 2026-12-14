// Car order state machine (IPICO-191 / IPICO-192): see car_order.h for the rules. Pure: no hardware, no log.
#include "car_order.h"

#include <string.h>

#include "ams.h"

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
static int32_t cyc_diff(const car_order_t *s, uint32_t n) {
    if (s->total > 1) {
        const uint32_t last = s->total - 1;
        if (n == s->C + 1 || (s->C == last && n == 0)) return 1;
        if (s->C == n + 1 || (s->C == 0 && n == last)) return -1;
    }
    return (int32_t)n - (int32_t)s->C;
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

// A 27 01 with the number on the phone; R follows it and the 500 ms window starts.
static void send_27(car_order_t *s, uint32_t now, co_out_t *o) {
    o->send_27_01 = true;
    o->number = s->C;
    s->R = s->C;
    s->have27 = true;
    s->last27_ms = now;
    s->ignored = false;
}

// Plans an order (START: back T steps; select n) and sends its first command. The order's C is its target.
static void begin(car_order_t *s, bool start, uint32_t n, uint32_t pos, uint32_t now, co_out_t *o) {
    ams_plan_dir_t dir = AMS_PLAN_NONE;
    int cnt;
    uint32_t target, titles;
    if (start) {
        const uint32_t t = switches_recent(s, now);
        cnt = ams_cmd_plan(AMS_RADIO_START, 0, t, pos, &dir);
        target = step_track(s, s->C, -(int64_t)t);
        titles = t;
    } else {
        const int32_t diff = cyc_diff(s, n);
        cnt = ams_cmd_plan(AMS_RADIO_GOTO, diff, 0, pos, &dir);
        target = n;
        titles = diff < 0 ? (uint32_t)(-diff) : (uint32_t)diff;
    }
    s->C = target;
    s->active = true;
    s->titles = titles;
    s->cmds_left = 0;
    s->in_flight = false;
    if (cnt > 0 && dir != AMS_PLAN_NONE) {
        s->cmd = dir == AMS_PLAN_NEXT ? CO_CMD_NEXT : CO_CMD_PREV;
        s->cmds_left = (uint8_t)(cnt - 1);
        s->in_flight = true;
        o->send = s->cmd;
    }
}

// The current order is complete (no command in flight or waiting, no title expected): it is settled, the queue goes on
// (no 27 01 for this order), and when nothing is queued and R != C one 27 01 with C is sent.
static void advance(car_order_t *s, uint32_t pos, uint32_t now, co_out_t *o) {
    while (s->active && !s->in_flight && s->cmds_left == 0 && s->titles == 0) {
        s->active = false;
        o->settled++;
        if (s->qn == 0) break;
        const co_queued_t e = s->q[s->qhead];
        s->qhead = (uint8_t)((s->qhead + 1) % CO_QUEUE_MAX);
        s->qn--;
        begin(s, e.start, e.n, pos, now, o);
    }
    if (!s->active && s->R != s->C) send_27(s, now, o);
}

static void done_check(car_order_t *s, uint32_t pos, uint32_t now, co_out_t *o) {
    if (s->active && !s->in_flight && s->cmds_left == 0 && s->titles == 0) advance(s, pos, now, o);
}

void co_init(car_order_t *s, uint32_t total) {
    memset(s, 0, sizeof *s);
    s->total = total;
}

void co_reset(car_order_t *s, uint32_t current) {
    const uint32_t total = s->total;
    memset(s, 0, sizeof *s);
    s->total = total;
    s->C = current;
    s->R = current;
}

co_out_t co_radio(car_order_t *s, co_radio_kind_t kind, uint32_t n, uint32_t pos_ms, uint32_t now_ms) {
    co_out_t o;
    memset(&o, 0, sizeof o);
    const bool start = kind == CO_RADIO_START;
    if (kind == CO_RADIO_NEXT) n = step_track(s, s->R, 1);  // the number the radio expects: R + 1, taken at arrival
    if (!s->active && s->qn == 0) {
        if (!start) {
            const int32_t diff = cyc_diff(s, n);
            if (diff < 0 && ams_ignore_back_select(diff, s->have27, now_ms, s->last27_ms, s->ignored)) {
                s->ignored = true;
                o.ignored = true;
                o.send_27_01 = true;  // the same 27 01 again, with the number on the phone; the window does not restart
                o.number = s->C;
                o.settled = 1;
                return o;
            }
        }
        begin(s, start, n, pos_ms, now_ms, &o);
        done_check(s, pos_ms, now_ms, &o);
        return o;
    }
    if (s->qn >= CO_QUEUE_MAX) {
        o.dropped = true;
        o.settled = 1;
        return o;
    }
    s->q[(s->qhead + s->qn) % CO_QUEUE_MAX] = (co_queued_t){start, n};
    s->qn++;
    return o;
}

co_out_t co_att_ack(car_order_t *s, bool ok, uint32_t pos_ms, uint32_t now_ms) {
    co_out_t o;
    memset(&o, 0, sizeof o);
    if (!s->active || !s->in_flight) return o;
    s->in_flight = false;
    if (!ok) {  // the phone refused: the rest of the order is cancelled
        s->cmds_left = 0;
        s->titles = 0;
        advance(s, pos_ms, now_ms, &o);
        return o;
    }
    if (s->cmds_left > 0) {
        s->cmds_left--;
        s->in_flight = true;
        o.send = s->cmd;
        return o;
    }
    s->last_ack_ms = now_ms;
    done_check(s, pos_ms, now_ms, &o);
    return o;
}

co_out_t co_title(car_order_t *s, uint32_t pos_ms, uint32_t now_ms) {
    co_out_t o;
    memset(&o, 0, sizeof o);
    if (s->active && s->titles > 0) {  // the title of one of our commands
        s->titles--;
        done_check(s, pos_ms, now_ms, &o);
        return o;
    }
    // a title with no command of ours: the phone moved on by itself
    s->C = step_track(s, s->C, 1);
    note_switch(s, now_ms);
    send_27(s, now_ms, &o);
    return o;
}

co_out_t co_tick(car_order_t *s, uint32_t pos_ms, uint32_t now_ms) {
    co_out_t o;
    memset(&o, 0, sizeof o);
    if (s->active && !s->in_flight && s->cmds_left == 0 && s->titles > 0 &&
        (uint32_t)(now_ms - s->last_ack_ms) >= CO_TITLE_WAIT_MS) {
        s->titles = 0;  // the title did not come: the order completes
        advance(s, pos_ms, now_ms, &o);
    }
    return o;
}

uint32_t co_current(const car_order_t *s) {
    return s->C;
}

uint32_t co_known_by_radio(const car_order_t *s) {
    return s->R;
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
