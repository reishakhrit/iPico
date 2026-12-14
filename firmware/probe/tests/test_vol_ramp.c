// Volume ramp (IPICO-130, decision 10204): vol_ramp.c, pure state machine with fake time. Host only.
// The phone is simulated: a VolUp or VolDown command moves the value to the next point of the observed grid
// (395, 458, 520, 583, 645, 708, 770, 833, 895, 958, and 1000 at the top). No hardware, no clock.
// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/vol_ramp.c firmware/probe/tests/test_vol_ramp.c -o /tmp/test_vol_ramp
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "vol_ramp.h"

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

// ---------------------------------------------------------------- fake phone

// Grid index 0..15: the observed points from 395 (index 5) to 958 (index 14); index 15 is 100 %.
// Indices 0..4 are below the observed range and only extrapolated (not measured).
static const int32_t grid[16] = {83, 146, 208, 271, 333, 395, 458, 520, 583, 645, 708, 770, 833, 895, 958, 1000};

typedef struct {
    int idx;          // position on the grid
    bool silent;      // true: commands are accepted, the value does not change
} phone_t;

static int32_t phone_value(const phone_t *p) { return grid[p->idx]; }

static void phone_command(phone_t *p, int cmd) {
    if (p->silent) return;
    if (cmd == VR_CMD_VOLUP && p->idx < 15) p->idx++;
    if (cmd == VR_CMD_VOLDOWN && p->idx > 0) p->idx--;
}

// Drives the ramp: each command is accepted (ATT 0x00), the value comes 300 ms later; time moves in 100 ms steps
// when nothing is sent. out carries the first command already (from the event that started it).
// Returns the number of commands sent. Stops when done, or after max_cmds commands.
static int run_ramp(vr_t *s, phone_t *p, uint32_t *now, vr_out_t *out, int max_cmds) {
    int cmds = 0;
    int guard = 0;
    while (s->state != VR_DONE && cmds < max_cmds && guard++ < 10000) {
        if (out->send) {
            int cmd = out->send;
            cmds++;
            vr_event(s, VR_EV_ACK, 0, *now, out);          // ATT 0x00: accepted
            *now += 300;
            phone_command(p, cmd);
            vr_event(s, VR_EV_VALUE, phone_value(p), *now, out);  // may set out->send for the next command
            continue;
        }
        *now += 100;
        vr_event(s, VR_EV_TICK, 0, *now, out);
    }
    return cmds;
}

// Start a run: A2DP up, a first value after it, the settle, then the command list. Leaves out with the first command.
static void start_run(vr_t *s, phone_t *p, uint32_t *now, vr_out_t *out, int32_t before_a2dp) {
    memset(out, 0, sizeof *out);
    vr_init(s, 900);
    vr_event(s, VR_EV_VALUE, before_a2dp, *now, out);
    vr_event(s, VR_EV_A2DP_UP, 0, *now += 1000, out);
    vr_event(s, VR_EV_VALUE, phone_value(p), *now += 200, out);
    vr_event(s, VR_EV_TICK, 0, *now += 1100, out);
    vr_event(s, VR_EV_COMMANDS, 1, *now += 100, out);
}

// ---------------------------------------------------------------- gate (decision 10204, point 1)

static void test_may_start(void) {
    CHECK(vr_may_start(false, true, false), "fresh boot, AMS ready, no pending command: may start");
    CHECK(!vr_may_start(true, true, false), "already adjusted in this power session: no start");
    CHECK(!vr_may_start(false, false, false), "AMS not ready: no start");
    CHECK(!vr_may_start(false, true, true), "a command is pending (autoplay or car button): no start");
}

// ---------------------------------------------------------------- pure step rule (target 900, step 62)

static void test_next_step_grid(void) {
    CHECK(vr_next_step(833, 900, 62) == 1, "833 -> up, got %d", vr_next_step(833, 900, 62));
    CHECK(vr_next_step(895, 900, 62) == 0, "895 -> done (5 from target), got %d", vr_next_step(895, 900, 62));
    CHECK(vr_next_step(958, 900, 62) == -1, "958 -> down (58 from target), got %d", vr_next_step(958, 900, 62));
    CHECK(vr_next_step(395, 900, 62) == 1, "395 -> up, got %d", vr_next_step(395, 900, 62));
    CHECK(vr_next_step(541, 900, 62) == 1, "541 (off grid) -> up, got %d", vr_next_step(541, 900, 62));
    CHECK(vr_next_step(900, 900, 62) == 0, "on target -> done");
    CHECK(vr_next_step(899, 900, 62) == 0, "899 -> done");
}

static void test_next_step_edges(void) {
    CHECK(vr_next_step(0, 900, 62) == 1, "0 -> up, got %d", vr_next_step(0, 900, 62));
    CHECK(vr_next_step(1000, 900, 62) == -1, "1000 -> down (938 is closer), got %d", vr_next_step(1000, 900, 62));
    // Off-grid pair 937 / 875: 937 steps down to 875 (25 from target, closer than 37); 875 stops (937 is farther).
    CHECK(vr_next_step(937, 900, 62) == -1, "937 -> down to 875 (25 < 37), got %d", vr_next_step(937, 900, 62));
    CHECK(vr_next_step(875, 900, 62) == 0, "875 -> done (937 is 37 away, farther than 25), got %d",
          vr_next_step(875, 900, 62));
}

// ---------------------------------------------------------------- baseline: start after A2DP (point 2)

static void test_value_before_a2dp_does_not_start(void) {
    vr_t s;
    vr_out_t out;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_VALUE, 541, 1000, &out);
    CHECK(!out.log_start && out.send == 0, "value before A2DP: no start");
    vr_event(&s, VR_EV_A2DP_UP, 0, 17040, &out);
    CHECK(out.log_start, "A2DP up starts the ramp");
    CHECK(out.send == 0, "A2DP alone sends no command");
}

static void test_baseline_after_a2dp_with_settle(void) {
    vr_t s;
    vr_out_t out;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_VALUE, 541, 14970, &out);      // AMS value before the route exists
    vr_event(&s, VR_EV_A2DP_UP, 0, 17040, &out);
    vr_event(&s, VR_EV_VALUE, 833, 17240, &out);      // the route value, 200 ms after A2DP
    vr_event(&s, VR_EV_TICK, 0, 17640, &out);         // 400 ms of settle: not final yet
    CHECK(!out.log_baseline, "baseline not final before the 1 s settle");
    vr_event(&s, VR_EV_TICK, 0, 18240, &out);         // 1000 ms after the last change
    CHECK(out.log_baseline, "baseline final after 1 s without change");
    CHECK(out.from == 833 && out.to == 833, "baseline is the route value 833, got %d/%d", out.from, out.to);
    CHECK(!s.baseline_fallback, "no fallback when a value came after A2DP");
}

static void test_settle_restarts_on_change(void) {
    vr_t s;
    vr_out_t out;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_A2DP_UP, 0, 0, &out);
    vr_event(&s, VR_EV_VALUE, 833, 200, &out);
    vr_event(&s, VR_EV_VALUE, 834, 900, &out);        // a later change restarts the settle timer
    vr_event(&s, VR_EV_TICK, 0, 1500, &out);          // 600 ms after the restart: not final yet
    CHECK(!out.log_baseline, "settle restarted by the later value");
    vr_event(&s, VR_EV_TICK, 0, 1900, &out);
    CHECK(out.log_baseline, "final 1 s after the last change");
}

static void test_fallback_without_value_after_a2dp(void) {
    vr_t s;
    vr_out_t out;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_VALUE, 541, 1000, &out);       // known before A2DP only
    vr_event(&s, VR_EV_A2DP_UP, 0, 2000, &out);
    vr_event(&s, VR_EV_TICK, 0, 4900, &out);          // 2.9 s: not yet
    CHECK(!out.log_baseline, "no fallback before 3 s after A2DP");
    vr_event(&s, VR_EV_TICK, 0, 5000, &out);          // 3 s after A2DP
    CHECK(out.log_baseline && s.baseline_fallback, "fallback to the last value after 3 s");
    CHECK(out.from == 541, "fallback uses the last known value 541, got %d", out.from);
}

static void test_no_value_at_all_stops(void) {
    vr_t s;
    vr_out_t out;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_A2DP_UP, 0, 0, &out);
    vr_event(&s, VR_EV_TICK, 0, 3000, &out);
    CHECK(out.log_stop && s.state == VR_DONE, "no value after A2DP and no earlier value: stop");
    CHECK(s.reason == VR_STOP_NO_VALUE, "reason no-value, got %d", (int)s.reason);
}

// ---------------------------------------------------------------- commands and first step

static void test_start_at_target_does_nothing(void) {
    vr_t s;
    vr_out_t out;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_A2DP_UP, 0, 0, &out);
    vr_event(&s, VR_EV_VALUE, 900, 200, &out);
    vr_event(&s, VR_EV_TICK, 0, 1300, &out);
    CHECK(out.log_baseline, "baseline final");
    vr_event(&s, VR_EV_COMMANDS, 1, 1400, &out);
    CHECK(out.send == 0 && s.state == VR_DONE && s.reason == VR_STOP_DONE, "at target: done without a command");
}

static void test_commands_missing_times_out(void) {
    vr_t s;
    vr_out_t out;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_A2DP_UP, 0, 0, &out);
    vr_event(&s, VR_EV_VALUE, 541, 100, &out);
    vr_event(&s, VR_EV_TICK, 0, 1100, &out);
    vr_event(&s, VR_EV_COMMANDS, 0, 1200, &out);      // list without VolUp/VolDown: wait
    CHECK(out.send == 0 && s.state != VR_DONE, "missing commands: wait");
    vr_event(&s, VR_EV_TICK, 0, 11100, &out);         // 10 s after the baseline
    CHECK(s.state == VR_DONE && s.reason == VR_STOP_NO_COMMANDS, "no commands for 10 s: stop, got %d", (int)s.reason);
}

static void test_first_step_up_from_541(void) {
    vr_t s;
    vr_out_t out;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_A2DP_UP, 0, 0, &out);
    vr_event(&s, VR_EV_VALUE, 541, 100, &out);
    vr_event(&s, VR_EV_TICK, 0, 1100, &out);
    vr_event(&s, VR_EV_COMMANDS, 1, 1200, &out);
    CHECK(out.send == VR_CMD_VOLUP, "541 -> VolUp, got %d", out.send);
}

static void test_first_step_down_from_100(void) {
    vr_t s;
    vr_out_t out;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_A2DP_UP, 0, 0, &out);
    vr_event(&s, VR_EV_VALUE, 1000, 100, &out);
    vr_event(&s, VR_EV_TICK, 0, 1100, &out);
    vr_event(&s, VR_EV_COMMANDS, 1, 1200, &out);
    CHECK(out.send == VR_CMD_VOLDOWN, "1000 -> VolDown, got %d", out.send);
}

// ---------------------------------------------------------------- full runs on the fake phone

static void test_grid_run_from_395(void) {
    vr_t s;
    vr_out_t out;
    phone_t p = {5, false};                           // 395
    uint32_t now = 0;
    start_run(&s, &p, &now, &out, 541);
    int cmds = run_ramp(&s, &p, &now, &out, 30);
    CHECK(s.state == VR_DONE && s.reason == VR_STOP_DONE, "395 run ends done, got reason %d", (int)s.reason);
    CHECK(phone_value(&p) == 895, "395 run ends at 895, got %d", phone_value(&p));
    CHECK(cmds == 8, "395 -> 895 is 8 steps, got %d commands", cmds);
}

static void test_100_start_steps_down_to_895(void) {
    // Top of the range: VolDown from 1000 gives 958 (a step of 42), then 958 -> 895 (63).
    vr_t s;
    vr_out_t out;
    phone_t p = {15, false};                          // 1000
    uint32_t now = 0;
    start_run(&s, &p, &now, &out, 1000);
    CHECK(out.send == VR_CMD_VOLDOWN, "100 %% start: VolDown, got %d", out.send);
    int cmds = run_ramp(&s, &p, &now, &out, 10);
    CHECK(s.reason == VR_STOP_DONE, "100 %% run ends done, got %d", (int)s.reason);
    CHECK(phone_value(&p) == 895, "100 %% run ends at 895, got %d", phone_value(&p));
    CHECK(cmds == 2, "1000 -> 958 -> 895 is 2 commands, got %d", cmds);
}

static void test_measured_step_is_used(void) {
    vr_t s;
    vr_out_t out;
    phone_t p = {5, false};                           // 395
    uint32_t now = 0;
    start_run(&s, &p, &now, &out, 395);
    CHECK(out.send == VR_CMD_VOLUP, "395 up");
    vr_event(&s, VR_EV_ACK, 0, now, &out);
    phone_command(&p, VR_CMD_VOLUP);
    vr_event(&s, VR_EV_VALUE, phone_value(&p), now += 300, &out);   // 458: +63, explained
    CHECK(out.log_step && out.dt_ms == 300, "step logged with dt 300 ms, got %lu", (unsigned long)out.dt_ms);
    CHECK(s.step == 63, "measured step is the observed 63, got %d", (int)s.step);
}

static void test_change_in_wrong_direction_is_external(void) {
    vr_t s;
    vr_out_t out;
    uint32_t now = 0;
    phone_t p = {5, false};
    start_run(&s, &p, &now, &out, 395);
    vr_event(&s, VR_EV_ACK, 0, now, &out);            // VolUp was sent
    vr_event(&s, VR_EV_VALUE, 333, now += 300, &out); // the value went down: not ours
    CHECK(s.state == VR_DONE && s.reason == VR_STOP_EXTERNAL, "wrong direction: external change, got %d", (int)s.reason);
}

static void test_change_not_explained_is_external(void) {
    vr_t s;
    vr_out_t out;
    uint32_t now = 0;
    phone_t p = {5, false};
    start_run(&s, &p, &now, &out, 395);
    vr_event(&s, VR_EV_ACK, 0, now, &out);
    vr_event(&s, VR_EV_VALUE, 695, now += 300, &out); // +300 after one command: not a step
    CHECK(s.reason == VR_STOP_EXTERNAL, "+300 is not a step: external, got %d", (int)s.reason);
}

static void test_same_value_is_ignored(void) {
    vr_t s;
    vr_out_t out;
    uint32_t now = 0;
    phone_t p = {5, false};
    start_run(&s, &p, &now, &out, 395);
    vr_event(&s, VR_EV_ACK, 0, now, &out);
    vr_event(&s, VR_EV_VALUE, 395, now += 300, &out); // the same value as before: no reaction
    CHECK(s.state != VR_DONE && out.send == 0, "same value: still waiting, no reaction");
}

static void test_budget_steps(void) {
    // A phone that moves by exactly one step per accepted command, with no grid top: the budget must stop it.
    vr_t s;
    vr_out_t out;
    uint32_t now = 0;
    int32_t value = 395;
    int cmds = 0;
    memset(&out, 0, sizeof out);
    vr_init(&s, 2000);                                 // unreachable on purpose
    vr_event(&s, VR_EV_A2DP_UP, 0, now, &out);
    vr_event(&s, VR_EV_VALUE, value, now += 100, &out);
    vr_event(&s, VR_EV_TICK, 0, now += 1100, &out);
    vr_event(&s, VR_EV_COMMANDS, 1, now += 100, &out);
    while (s.state != VR_DONE && cmds < 100) {
        if (out.send) {
            cmds++;
            vr_event(&s, VR_EV_ACK, 0, now, &out);
            value += VR_DEFAULT_STEP;
            vr_event(&s, VR_EV_VALUE, value, now += 300, &out);
            continue;
        }
        vr_event(&s, VR_EV_TICK, 0, now += 100, &out);
    }
    CHECK(s.reason == VR_STOP_BUDGET, "24-step budget: reason budget, got %d", (int)s.reason);
    CHECK(cmds == VR_MAX_STEPS, "exactly %d commands, got %d", VR_MAX_STEPS, cmds);
}

static void test_budget_time(void) {
    vr_t s;
    vr_out_t out;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_A2DP_UP, 0, 0, &out);
    vr_event(&s, VR_EV_VALUE, 541, 100, &out);
    vr_event(&s, VR_EV_TICK, 0, 1100, &out);
    vr_event(&s, VR_EV_COMMANDS, 1, 119999, &out);    // just before 120 s after A2DP: still a command
    CHECK(out.send != 0 && s.reason == VR_STOP_NONE, "119.999 s: not yet the budget, got %d", (int)s.reason);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_A2DP_UP, 0, 0, &out);
    vr_event(&s, VR_EV_VALUE, 541, 100, &out);
    vr_event(&s, VR_EV_TICK, 0, 1100, &out);
    vr_event(&s, VR_EV_COMMANDS, 1, 120000, &out);    // 120 s after A2DP: the time budget is over
    CHECK(s.reason == VR_STOP_BUDGET && out.send == 0, "120 s budget reached, got %d", (int)s.reason);
}

// ---------------------------------------------------------------- failures (decision 10204, point 5)

static void test_att_error_retries_then_stops(void) {
    vr_t s;
    vr_out_t out;
    uint32_t now = 0;
    phone_t p = {5, false};
    start_run(&s, &p, &now, &out, 395);
    int resends = 0;
    for (int i = 0; i < 3; i++) {
        vr_event(&s, VR_EV_ACK, 0x08, now += 100, &out);   // ATT error
        if (out.send == VR_CMD_VOLUP) resends++;
    }
    CHECK(resends == 2, "two retries of the same command, got %d", resends);
    CHECK(s.state == VR_DONE && s.reason == VR_STOP_ATT, "third error stops with att, got %d", (int)s.reason);
}

static void test_silent_writes_stop_with_no_change(void) {
    vr_t s;
    vr_out_t out;
    uint32_t now = 0;
    phone_t p = {5, true};                            // accepted, but the value never moves
    start_run(&s, &p, &now, &out, 395);
    int sent = 0;
    for (int i = 0; i < 6 && s.state != VR_DONE; i++) {
        if (out.send) sent++;
        vr_event(&s, VR_EV_ACK, 0, now += 100, &out);     // accepted
        vr_event(&s, VR_EV_TICK, 0, now += 5000, &out);   // no changed value for 3 s, and the 5 s pace is over
    }
    CHECK(sent == 3, "three accepted writes without change, then stop: sent %d", sent);
    CHECK(s.reason == VR_STOP_NO_CHANGE, "reason no-change, got %d", (int)s.reason);
}

// IPICO-190: VR_EV_OTHER_CMD carries the AMS command id (Play 0, Pause 1, Toggle 2, Next 3, Previous 4, VolUp 5,
// VolDown 6). Only a volume command another party sends stops the run; a transport command does not.
static void test_volume_command_during_run_stops(void) {
    const int32_t volumes[2] = {5, 6};  // VolUp, VolDown
    for (int k = 0; k < 2; k++) {
        vr_t s;
        vr_out_t out;
        uint32_t now = 0;
        phone_t p = {5, false};
        start_run(&s, &p, &now, &out, 395);
        vr_event(&s, VR_EV_ACK, 0, now += 100, &out);
        vr_event(&s, VR_EV_OTHER_CMD, volumes[k], now += 100, &out);   // a car button or autoplay sends a volume command
        CHECK(s.state == VR_DONE && s.reason == VR_STOP_OTHER_CMD, "AMS id %d during the run stops it, got %d",
              (int)volumes[k], (int)s.reason);
        CHECK(out.send == 0, "no further command after the volume command (AMS id %d)", (int)volumes[k]);
    }
}

// Like run_ramp, but the car sends a transport command (Play, Pause, Toggle in turn) while no volume command is
// pending. The ramp must not stop and must not change the command it sends.
static int run_with_transport(vr_t *s, phone_t *p, uint32_t *now, vr_out_t *out, int max_cmds) {
    const int32_t transport[3] = {0, 1, 2};  // Play, Pause, Toggle
    int cmds = 0;
    int guard = 0;
    int k = 0;
    while (s->state != VR_DONE && cmds < max_cmds && guard++ < 10000) {
        if (out->send) {
            int cmd = out->send;
            cmds++;
            vr_event(s, VR_EV_ACK, 0, *now, out);
            *now += 300;
            phone_command(p, cmd);
            vr_event(s, VR_EV_VALUE, phone_value(p), *now, out);
            continue;
        }
        *now += 100;
        vr_event(s, VR_EV_TICK, 0, *now, out);
        if (!out->send && s->state != VR_DONE) {
            vr_event(s, VR_EV_OTHER_CMD, transport[k++ % 3], *now, out);
        }
    }
    return cmds;
}

static void test_transport_command_during_run_does_not_stop(void) {
    vr_t s;
    vr_out_t out;
    uint32_t now = 0;
    phone_t p = {6, false};                           // 458: 7 VolUp steps to 895
    start_run(&s, &p, &now, &out, 458);
    int sent = run_with_transport(&s, &p, &now, &out, 20);
    CHECK(s.state == VR_DONE && s.reason == VR_STOP_DONE, "Play/Pause/Toggle during the run: the ramp is done, got %d",
          (int)s.reason);
    CHECK(sent == 7, "7 steps from 458 to 895 with transport commands in between, sent %d", sent);
    CHECK(phone_value(&p) == 895, "the phone ends at 895, got %ld", (long)phone_value(&p));
}

static void test_disconnect_stops_while_waiting_for_baseline(void) {
    vr_t s;
    vr_out_t out;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_A2DP_UP, 0, 0, &out);
    vr_event(&s, VR_EV_DISCONNECT, 0, 500, &out);
    CHECK(s.state == VR_DONE && s.reason == VR_STOP_DISCONNECT, "disconnect while waiting for the baseline");
}

static void test_disconnect_stops_during_steps(void) {
    vr_t s;
    vr_out_t out;
    uint32_t now = 0;
    phone_t p = {5, false};
    start_run(&s, &p, &now, &out, 395);
    vr_event(&s, VR_EV_ACK, 0, now += 100, &out);
    vr_event(&s, VR_EV_DISCONNECT, 0, now += 100, &out);
    CHECK(s.state == VR_DONE && s.reason == VR_STOP_DISCONNECT && out.send == 0, "disconnect during a step: stop, no command");
}

static void test_done_is_absorbing(void) {
    vr_t s;
    vr_out_t out;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_A2DP_UP, 0, 0, &out);
    vr_event(&s, VR_EV_DISCONNECT, 0, 500, &out);
    vr_event(&s, VR_EV_A2DP_UP, 0, 600, &out);
    vr_event(&s, VR_EV_VALUE, 541, 700, &out);
    vr_event(&s, VR_EV_COMMANDS, 1, 800, &out);
    CHECK(!out.log_start && out.send == 0 && !out.log_baseline, "after DONE nothing happens");
}

// ---------------------------------------------------------------- start order (A2DP and AMS in either order)

static void test_start_decision_order(void) {
    // No A2DP for this connection: wait, whatever AMS does.
    CHECK(vr_start_decision(false, false, true, false, 0, 0) == VR_START_WAIT, "no A2DP -> wait");
    // A2DP first, AMS not ready yet: wait; AMS ready within the budget: go.
    CHECK(vr_start_decision(true, false, false, false, 0, 0) == VR_START_WAIT, "A2DP at 0, AMS not ready -> wait");
    CHECK(vr_start_decision(true, false, true, false, 0, 2000) == VR_START_GO, "AMS ready at 2000 ms -> go");
    // AMS first, A2DP later: go at the A2DP event.
    CHECK(vr_start_decision(true, false, true, false, 0, 0) == VR_START_GO, "AMS ready then A2DP at 0 -> go");
}

static void test_start_decision_command_slot(void) {
    CHECK(vr_start_decision(true, false, true, true, 0, 0) == VR_START_WAIT, "command pending at 0 -> wait");
    CHECK(vr_start_decision(true, false, true, false, 0, 4000) == VR_START_GO, "pending cleared at 4000 ms -> go");
    CHECK(vr_start_decision(true, false, true, true, 0, 9999) == VR_START_WAIT, "pending at 9999 ms -> still wait");
    CHECK(vr_start_decision(true, false, true, true, 0, 10000) == VR_START_SKIP_BUSY, "pending at 10000 ms -> skip busy");
}

static void test_start_decision_not_ready_budget(void) {
    CHECK(vr_start_decision(true, false, false, false, 0, 9999) == VR_START_WAIT, "AMS not ready at 9999 ms -> wait");
    CHECK(vr_start_decision(true, false, false, false, 0, 10000) == VR_START_SKIP_NOT_READY,
          "AMS not ready at 10000 ms -> skip not ready");
    CHECK(VR_START_RETRY_MS == 10000u, "retry budget is 10 s");
}

static void test_start_decision_adjusted_skips_at_once(void) {
    CHECK(vr_start_decision(true, true, true, false, 0, 0) == VR_START_SKIP_ADJUSTED, "adjusted: skip at once");
    CHECK(vr_start_decision(true, true, false, true, 0, 0) == VR_START_SKIP_ADJUSTED, "adjusted wins over not ready");
}

// ---------------------------------------------------------------- command list known before A2DP (lead, review)
// Real logs: the available-commands list (VolUp and VolDown) arrives before A2DP (15.27 s vs 17.04 s).
// The machine must remember it from any state, so a run does not wait for a list event that never comes again.

static void test_commands_known_before_a2dp_decides_at_baseline(void) {
    vr_t s;
    vr_out_t out;
    uint32_t now = 0;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_COMMANDS, 1, now += 100, &out);     // list with VolUp and VolDown, before A2DP
    vr_event(&s, VR_EV_VALUE, 541, now += 100, &out);      // AMS value before the route
    vr_event(&s, VR_EV_A2DP_UP, 0, now += 2000, &out);
    vr_event(&s, VR_EV_VALUE, 395, now += 200, &out);      // route value after A2DP
    CHECK(out.send == 0, "no command before the baseline is final");
    vr_event(&s, VR_EV_TICK, 0, now += 1000, &out);        // settle done: the run decides at once
    CHECK(out.log_baseline, "baseline final");
    CHECK(out.send == VR_CMD_VOLUP, "list known: first command VolUp at the end of the baseline, got %d", out.send);
    CHECK(s.state == VR_STEP_WAIT, "state after the first command is step wait, got %d", (int)s.state);
}

static void test_commands_without_volup_stops_after_10s(void) {
    vr_t s;
    vr_out_t out;
    uint32_t now = 0;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_COMMANDS, 0, now += 100, &out);     // list without VolUp/VolDown
    vr_event(&s, VR_EV_A2DP_UP, 0, now += 2000, &out);
    vr_event(&s, VR_EV_VALUE, 541, now += 200, &out);
    vr_event(&s, VR_EV_TICK, 0, now += 1000, &out);        // baseline final at 541
    CHECK(out.log_baseline && out.send == 0, "baseline final, no command: list has no VolUp");
    vr_event(&s, VR_EV_TICK, 0, now + 9900, &out);         // 9.9 s after the baseline
    CHECK(s.state == VR_WAIT_COMMANDS, "waits in WAIT_COMMANDS before 10 s, got %d", (int)s.state);
    vr_event(&s, VR_EV_TICK, 0, now + 10000, &out);        // 10 s after the baseline
    CHECK(s.state == VR_DONE && s.reason == VR_STOP_NO_COMMANDS, "no VolUp for 10 s: stop no-commands, got %d",
          (int)s.reason);
}

static void test_list_change_after_start_has_no_effect(void) {
    vr_t s;
    vr_out_t out;
    uint32_t now = 0;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_COMMANDS, 1, now += 100, &out);     // 7 entries, VolUp present
    vr_event(&s, VR_EV_A2DP_UP, 0, now += 2000, &out);
    vr_event(&s, VR_EV_VALUE, 395, now += 200, &out);
    vr_event(&s, VR_EV_TICK, 0, now += 1000, &out);
    CHECK(out.send == VR_CMD_VOLUP, "first command VolUp, got %d", out.send);
    vr_event(&s, VR_EV_COMMANDS, 1, now += 100, &out);     // list changes to 5 entries, VolUp still there
    CHECK(out.send == 0 && s.state == VR_STEP_WAIT, "a new list with VolUp during a step has no effect");
    vr_event(&s, VR_EV_VALUE, 458, now += 300, &out);
    CHECK(s.state != VR_DONE, "the run continues after the list change");
}

static void test_list_loses_volup_during_run_waits_then_stops(void) {
    // Proposal for the lead: a list without VolUp at the next decision waits (ads change the list); no command is sent;
    // the list back with VolUp resumes; 10 s without it stops with no-commands.
    vr_t s;
    vr_out_t out;
    uint32_t now = 0;
    memset(&out, 0, sizeof out);
    vr_init(&s, 900);
    vr_event(&s, VR_EV_COMMANDS, 1, now += 100, &out);
    vr_event(&s, VR_EV_A2DP_UP, 0, now += 2000, &out);
    vr_event(&s, VR_EV_VALUE, 395, now += 200, &out);
    vr_event(&s, VR_EV_TICK, 0, now += 1000, &out);
    CHECK(out.send == VR_CMD_VOLUP, "first command VolUp, got %d", out.send);
    vr_event(&s, VR_EV_ACK, 0, now += 100, &out);
    vr_event(&s, VR_EV_COMMANDS, 0, now += 100, &out);     // VolUp disappears while the command is in flight
    vr_event(&s, VR_EV_VALUE, 458, now += 300, &out);      // the step is still explained
    CHECK(out.send == 0, "list without VolUp at the next decision: no command");
    CHECK(s.state == VR_WAIT_COMMANDS, "waits for the list, got %d", (int)s.state);
    vr_event(&s, VR_EV_TICK, 0, now + 9000, &out);
    CHECK(s.state == VR_WAIT_COMMANDS, "no stop before 10 s without VolUp");
    vr_event(&s, VR_EV_COMMANDS, 1, now + 9100, &out);     // the list is back: the run resumes
    CHECK(out.send == VR_CMD_VOLUP, "list back with VolUp: next command VolUp, got %d", out.send);
    vr_event(&s, VR_EV_ACK, 0, now + 9200, &out);
    vr_event(&s, VR_EV_COMMANDS, 0, now + 9300, &out);
    vr_event(&s, VR_EV_TICK, 0, now + 19300, &out);        // 10 s without VolUp
    CHECK(s.state == VR_DONE && s.reason == VR_STOP_NO_COMMANDS, "10 s without VolUp: stop no-commands, got %d",
          (int)s.reason);
}

// ---------------------------------------------------------------- pace (owner, 2026-12-07): 5 s between commands

static void test_pace_next_command_waits_5s(void) {
    vr_t s;
    vr_out_t out;
    phone_t p = {5, false};                           // 395
    uint32_t now = 0;
    start_run(&s, &p, &now, &out, 395);
    CHECK(out.send == VR_CMD_VOLUP, "first command goes at once: VolUp, got %d", out.send);
    uint32_t t_cmd = now;
    vr_event(&s, VR_EV_ACK, 0, now += 100, &out);
    phone_command(&p, VR_CMD_VOLUP);
    vr_event(&s, VR_EV_VALUE, phone_value(&p), now += 200, &out);   // the confirming value at once (300 ms)
    CHECK(out.send == 0 && s.state == VR_PACE, "confirmed at once: still paced, state %d", (int)s.state);
    vr_event(&s, VR_EV_TICK, 0, t_cmd + 4900, &out);
    CHECK(out.send == 0, "no command at 4.9 s after the previous command");
    vr_event(&s, VR_EV_TICK, 0, t_cmd + 5000, &out);
    CHECK(out.send == VR_CMD_VOLUP && s.state == VR_STEP_WAIT, "next command at 5 s, got %d", out.send);
}

static void test_pace_user_change_stops_external(void) {
    // Nothing of ours is in flight during the pace: a value that differs from the last one is the user (or the route).
    vr_t s;
    vr_out_t out;
    phone_t p = {5, false};                           // 395
    uint32_t now = 0;
    start_run(&s, &p, &now, &out, 395);
    vr_event(&s, VR_EV_ACK, 0, now += 100, &out);
    phone_command(&p, VR_CMD_VOLUP);
    vr_event(&s, VR_EV_VALUE, phone_value(&p), now += 200, &out);   // 458, our step confirmed
    CHECK(s.state == VR_PACE, "paced after the confirmed step, state %d", (int)s.state);
    vr_event(&s, VR_EV_VALUE, 395, now += 1000, &out);              // the user turned it back
    CHECK(s.state == VR_DONE && s.reason == VR_STOP_EXTERNAL && out.send == 0,
          "user change during the pace: stop external-change, got %d", (int)s.reason);
}

static void test_pace_same_value_is_ignored(void) {
    vr_t s;
    vr_out_t out;
    phone_t p = {5, false};
    uint32_t now = 0;
    start_run(&s, &p, &now, &out, 395);
    vr_event(&s, VR_EV_ACK, 0, now += 100, &out);
    phone_command(&p, VR_CMD_VOLUP);
    vr_event(&s, VR_EV_VALUE, phone_value(&p), now += 200, &out);   // 458
    vr_event(&s, VR_EV_VALUE, phone_value(&p), now += 1000, &out);  // the same value again
    CHECK(s.state == VR_PACE && s.reason == VR_STOP_NONE, "same value during the pace: ignored, state %d", (int)s.state);
}

int main(void) {
    test_pace_user_change_stops_external();
    test_pace_same_value_is_ignored();
    test_pace_next_command_waits_5s();
    test_commands_known_before_a2dp_decides_at_baseline();
    test_commands_without_volup_stops_after_10s();
    test_list_change_after_start_has_no_effect();
    test_list_loses_volup_during_run_waits_then_stops();
    test_start_decision_order();
    test_start_decision_command_slot();
    test_start_decision_not_ready_budget();
    test_start_decision_adjusted_skips_at_once();
    test_may_start();
    test_next_step_grid();
    test_next_step_edges();
    test_value_before_a2dp_does_not_start();
    test_baseline_after_a2dp_with_settle();
    test_settle_restarts_on_change();
    test_fallback_without_value_after_a2dp();
    test_no_value_at_all_stops();
    test_start_at_target_does_nothing();
    test_commands_missing_times_out();
    test_first_step_up_from_541();
    test_first_step_down_from_100();
    test_grid_run_from_395();
    test_100_start_steps_down_to_895();
    test_measured_step_is_used();
    test_change_in_wrong_direction_is_external();
    test_change_not_explained_is_external();
    test_same_value_is_ignored();
    test_budget_steps();
    test_budget_time();
    test_att_error_retries_then_stops();
    test_silent_writes_stop_with_no_change();
    test_volume_command_during_run_stops();
    test_transport_command_during_run_does_not_stop();
    test_disconnect_stops_while_waiting_for_baseline();
    test_disconnect_stops_during_steps();
    test_done_is_absorbing();
    if (!failures) printf("OK: all vol ramp tests passed\n");
    return failures ? 1 : 0;
}
