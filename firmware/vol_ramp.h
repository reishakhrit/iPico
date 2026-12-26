// Phone volume ramp (IPICO-130, decision of 2026-12-07): after the first phone connection since the Pico was powered,
// the box steps the phone volume with AMS VolUp/VolDown towards 900 permille and stops. Pure state machine: no hardware,
// no clock (the caller passes now_ms), so it is tested on the host.
#ifndef VOL_RAMP_H
#define VOL_RAMP_H

#include <stdbool.h>
#include <stdint.h>

#define VR_TARGET_PERMILLE 900   // target phone volume (owner's decision: 90 %)
#define VR_DEFAULT_STEP 62       // one AMS VolUp/VolDown step, measured on the phone (1/16); replaced by the measured step
#define VR_MAX_STEPS 24          // budget of steps
#define VR_MAX_MS 120000u        // budget of time for the whole run (from the A2DP event; raised from 60 s for the pace below)
#define VR_MIN_STEP_MS 5000u     // pace: the next command only after the confirming value AND 5 s since the previous command
#define VR_SETTLE_MS 1000u       // no new value for this long: the baseline is final
#define VR_BASELINE_WAIT_MS 3000u  // after A2DP: no new value for this long: fallback to the last value
#define VR_STEP_WAIT_MS 3000u    // after a command: no changed value for this long: counts as a write without change
#define VR_COMMANDS_WAIT_MS 10000u // VolUp and VolDown missing from the command list for this long: stop
#define VR_ATT_RETRIES 2         // retries of a command write that the phone refused
#define VR_NO_CHANGE_LIMIT 3     // accepted writes without a change of the value: stop (limit or hearing protection)

// AMS remote command numbers (ams.h AMS_CMD_*): VolUp 5, VolDown 6 (names in bt/bt_ams.c ams_cmd_name).
#define VR_CMD_VOLUP 5
#define VR_CMD_VOLDOWN 6

typedef enum {
    VR_IDLE,            // not started
    VR_WAIT_BASELINE,   // waiting for the route volume after A2DP is established
    VR_WAIT_COMMANDS,   // baseline known; waiting for VolUp and VolDown in the command list
    VR_STEP_WAIT,       // a command was written; waiting for the changed value
    VR_PACE,            // the next command is due but the pace (VR_MIN_STEP_MS since the last command) is not over
    VR_DONE,            // finished (stop reason in vr_t.reason)
} vr_state_t;

typedef enum {
    VR_EV_A2DP_UP,      // AVDTP/A2DP connection established (value unused)
    VR_EV_VALUE,        // a volume value from AMS (value = permille, 0..1000)
    VR_EV_COMMANDS,     // the available-commands list changed (value = 1 when VolUp and VolDown are both in it, else 0)
    VR_EV_ACK,          // the write of the command was answered (value = ATT status, 0 = accepted)
    VR_EV_TICK,         // time passed (value unused; now_ms is the time)
    VR_EV_OTHER_CMD,    // another command was sent (car button, autoplay): the run must not overwrite it
    VR_EV_DISCONNECT,   // the phone disconnected
} vr_event_t;

typedef enum {
    VR_STOP_NONE,
    VR_STOP_DONE,           // at the target (within one step)
    VR_STOP_BUDGET,         // steps or time budget used up
    VR_STOP_NO_COMMANDS,    // VolUp and VolDown missing for VR_COMMANDS_WAIT_MS
    VR_STOP_NO_VALUE,       // no volume value after A2DP at all (nothing to use as baseline)
    VR_STOP_ATT,            // the phone refused the command VR_ATT_RETRIES+1 times
    VR_STOP_NO_CHANGE,      // VR_NO_CHANGE_LIMIT accepted writes without a changed value
    VR_STOP_EXTERNAL,       // the value moved in a way our last command does not explain (route or user change)
    VR_STOP_OTHER_CMD,      // another command was sent during the run
    VR_STOP_DISCONNECT,     // the phone disconnected
} vr_stop_t;

typedef struct {
    vr_state_t state;
    vr_stop_t reason;
    int32_t target;          // permille
    int32_t value;           // last volume value, -1 unknown
    int32_t before;          // value before the last command (for the measured step and the explanation check)
    int32_t step;            // measured step, VR_DEFAULT_STEP until measured
    int32_t dir;             // direction of the last command: +1 up, -1 down, 0 none
    uint32_t steps;          // commands written
    uint32_t no_change;      // accepted writes without a changed value
    uint8_t att_retries;     // retries of the current command
    bool a2dp_seen;          // A2DP established for this connection
    bool value_after_a2dp;   // a volume value arrived after A2DP (the baseline can settle)
    bool measured;           // the step was measured from a changed value (before that the default step is used)
    bool cmds_ok;            // the last command list had VolUp and VolDown (kept in every state, the list may arrive before A2DP)
    bool baseline_fallback;  // baseline taken from the last value (no new value after A2DP)
    uint32_t t_start;        // time of the start (budget)
    uint32_t t_mark;         // time of the last event that starts a wait (A2DP, last value, command, command list)
    uint32_t t_settle;       // time of the last value while waiting for the baseline
    uint32_t t_cmd;          // time of the last command (dt-ms of a step)
} vr_t;

// What the caller does after an event. Only one field of "send" is set per event.
typedef struct {
    uint8_t send;            // VR_CMD_VOLUP, VR_CMD_VOLDOWN or 0: write this remote command now
    bool log_start;          // MARK VOL ramp start (level 0)
    bool log_baseline;       // MARK VOL baseline (level 0)
    bool log_step;           // MARK VOL step (level 1)
    bool log_stop;           // MARK VOL ramp stop (level 0), reason in vr_t.reason
    int32_t from, to;        // for log_step and log_baseline: values
    uint32_t dt_ms;          // for log_step: time from the command to the changed value
} vr_out_t;

// Gate: the run may start only once per power session (adjusted_this_boot is false), with AMS ready and no command
// waiting in the single command slot (command_pending is false). Pure.
bool vr_may_start(bool adjusted_this_boot, bool ams_ready, bool command_pending);

// Start decision, evaluated at each event while the A2DP link is up (A2DP and AMS may come in either order).
// Retry budget: VR_START_RETRY_MS after the A2DP event; then give up with the reason of the last failed check.
#define VR_START_RETRY_MS 10000u
typedef enum {
    VR_START_WAIT,           // keep waiting (no A2DP for this connection, or not ready / busy within the budget)
    VR_START_GO,             // start the run now
    VR_START_SKIP_ADJUSTED,  // already adjusted in this power session: give up now
    VR_START_SKIP_BUSY,      // a command stayed in the slot for the whole budget: give up
    VR_START_SKIP_NOT_READY, // AMS stayed not ready for the whole budget: give up
} vr_start_t;
vr_start_t vr_start_decision(bool a2dp_pending, bool adjusted_this_boot, bool ams_ready, bool command_pending,
                             uint32_t a2dp_at_ms, uint32_t now_ms);

// Direction of the next step from value v towards target, with the measured step:
// +1 up, -1 down, 0 done (v is at the target or no step brings it closer to the target). Pure.
int vr_next_step(int32_t v, int32_t target, int32_t step);

// Start the state machine (state VR_IDLE; the caller has checked vr_may_start and sets the run as started).
void vr_init(vr_t *s, int32_t target_permille);

// Feed one event; out is cleared first. now_ms is the time of the event (monotonic, ms).
void vr_event(vr_t *s, vr_event_t ev, int32_t value, uint32_t now_ms, vr_out_t *out);

#endif
