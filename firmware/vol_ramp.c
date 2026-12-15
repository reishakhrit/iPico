// Phone volume ramp (IPICO-130): pure state machine, see vol_ramp.h for the rules.
#include "vol_ramp.h"

#include <string.h>

static int32_t iabs(int32_t x) { return x < 0 ? -x : x; }

bool vr_may_start(bool adjusted_this_boot, bool ams_ready, bool command_pending) {
    return !adjusted_this_boot && ams_ready && !command_pending;
}

vr_start_t vr_start_decision(bool a2dp_pending, bool adjusted_this_boot, bool ams_ready, bool command_pending,
                             uint32_t a2dp_at_ms, uint32_t now_ms) {
    if (!a2dp_pending) return VR_START_WAIT;
    if (adjusted_this_boot) return VR_START_SKIP_ADJUSTED;
    bool late = now_ms - a2dp_at_ms >= VR_START_RETRY_MS;
    if (!ams_ready) return late ? VR_START_SKIP_NOT_READY : VR_START_WAIT;
    if (command_pending) return late ? VR_START_SKIP_BUSY : VR_START_WAIT;
    return VR_START_GO;
}

int vr_next_step(int32_t v, int32_t target, int32_t step) {
    int32_t d = iabs(v - target);
    if (d == 0) return 0;
    if (iabs(v + step - target) < d) return 1;   // one step up is closer to the target
    if (iabs(v - step - target) < d) return -1;  // one step down is closer
    return 0;                                    // no step brings it closer: done
}

void vr_init(vr_t *s, int32_t target_permille) {
    memset(s, 0, sizeof *s);
    s->state = VR_IDLE;
    s->reason = VR_STOP_NONE;
    s->target = target_permille;
    s->value = -1;
    s->step = VR_DEFAULT_STEP;
}

static void stop(vr_t *s, vr_out_t *out, vr_stop_t why) {
    s->state = VR_DONE;
    s->reason = why;
    out->log_stop = true;
}

static void baseline_done(vr_t *s, vr_out_t *out, uint32_t now, bool fallback) {
    s->baseline_fallback = fallback;
    s->state = VR_WAIT_COMMANDS;
    s->t_mark = now;
    out->log_baseline = true;
    out->from = s->value;
    out->to = s->value;
}

// The next command, or the stop: budget, done. Used after the first baseline, after each changed value and after a timeout.
static void decide(vr_t *s, vr_out_t *out, uint32_t now) {
    if (s->steps >= VR_MAX_STEPS || now - s->t_start >= VR_MAX_MS) {
        stop(s, out, VR_STOP_BUDGET);
        return;
    }
    if (!s->cmds_ok) {  // the list lost VolUp or VolDown: send nothing while it is missing
        s->state = VR_WAIT_COMMANDS;
        if (now - s->t_mark >= VR_COMMANDS_WAIT_MS) stop(s, out, VR_STOP_NO_COMMANDS);
        return;
    }
    int dir = vr_next_step(s->value, s->target, s->step);
    if (dir == 0) {
        stop(s, out, VR_STOP_DONE);
        return;
    }
    if (s->steps > 0 && now - s->t_cmd < VR_MIN_STEP_MS) {  // pace: wait, the tick sends it later
        s->dir = dir;
        s->state = VR_PACE;
        return;
    }
    s->dir = dir;
    s->steps++;
    s->before = s->value;
    s->t_cmd = now;
    s->state = VR_STEP_WAIT;
    out->send = dir > 0 ? VR_CMD_VOLUP : VR_CMD_VOLDOWN;
}

void vr_event(vr_t *s, vr_event_t ev, int32_t value, uint32_t now, vr_out_t *out) {
    memset(out, 0, sizeof *out);
    if (s->state == VR_DONE) return;
    if (ev == VR_EV_COMMANDS && s->state != VR_DONE) {  // kept whatever the state
        s->cmds_ok = value == 1;
        if (!s->cmds_ok && s->state == VR_STEP_WAIT) s->t_mark = now;  // the list lost VolUp/VolDown: the 10 s start here
    }
    if (s->state == VR_IDLE) {
        if (ev == VR_EV_VALUE) {
            s->value = value;
        } else if (ev == VR_EV_A2DP_UP) {
            s->a2dp_seen = true;
            s->t_start = now;
            s->t_mark = now;
            s->state = VR_WAIT_BASELINE;
            out->log_start = true;
        }
        return;
    }
    if (ev == VR_EV_OTHER_CMD) {
        // only a volume command (VolUp or VolDown) overwrites the run; play, pause, next and the rest do not stop it (IPICO-190)
        if (value == VR_CMD_VOLUP || value == VR_CMD_VOLDOWN) stop(s, out, VR_STOP_OTHER_CMD);
        return;
    }
    if (ev == VR_EV_DISCONNECT) {
        stop(s, out, VR_STOP_DISCONNECT);
        return;
    }
    switch (s->state) {
    case VR_WAIT_BASELINE:
        if (ev == VR_EV_VALUE) {
            s->value = value;
            s->value_after_a2dp = true;
            s->t_settle = now;
        } else if (ev == VR_EV_TICK) {
            if (s->value_after_a2dp && now - s->t_settle >= VR_SETTLE_MS) {
                baseline_done(s, out, now, false);
            } else if (!s->value_after_a2dp && now - s->t_mark >= VR_BASELINE_WAIT_MS) {
                if (s->value >= 0) baseline_done(s, out, now, true);
                else stop(s, out, VR_STOP_NO_VALUE);
            }
            if (s->state == VR_WAIT_COMMANDS && s->cmds_ok) decide(s, out, now);  // list already known: no new event needed
        }
        return;
    case VR_WAIT_COMMANDS:
        if (ev == VR_EV_VALUE) {
            s->value = value;
        } else if (ev == VR_EV_COMMANDS) {
            if (value == 1) decide(s, out, now);
        } else if (ev == VR_EV_TICK) {
            if (now - s->t_mark >= VR_COMMANDS_WAIT_MS) stop(s, out, VR_STOP_NO_COMMANDS);
        }
        return;
    case VR_PACE:
        if (ev == VR_EV_VALUE) {
            // No command is in flight: any different value is a change we did not cause (the user turned it).
            if (value != s->value) {
                stop(s, out, VR_STOP_EXTERNAL);
                return;
            }
        } else if (ev == VR_EV_TICK && now - s->t_cmd >= VR_MIN_STEP_MS) {
            decide(s, out, now);  // the budget, the list and the next step are checked again here
        }
        return;
    case VR_STEP_WAIT:
        if (ev == VR_EV_ACK) {
            if (value != 0) {
                if (++s->att_retries > VR_ATT_RETRIES) {
                    stop(s, out, VR_STOP_ATT);
                } else {
                    out->send = s->dir > 0 ? VR_CMD_VOLUP : VR_CMD_VOLDOWN;  // the same command again
                }
            }
        } else if (ev == VR_EV_VALUE) {
            if (value == s->before) return;  // no change
            int32_t diff = value - s->before;
            bool sign_ok = (diff > 0 && s->dir > 0) || (diff < 0 && s->dir < 0);
            bool explained = sign_ok && iabs(diff - s->dir * s->step) <= s->step / 2;  // first change too: default step 62 until measured
            if (!explained) {
                stop(s, out, VR_STOP_EXTERNAL);
                return;
            }
            out->log_step = true;
            out->from = s->before;
            out->to = value;
            out->dt_ms = now - s->t_cmd;
            s->step = iabs(diff);
            s->measured = true;
            s->no_change = 0;
            s->att_retries = 0;
            s->value = value;
            decide(s, out, now);
        } else if (ev == VR_EV_TICK) {
            if (now - s->t_cmd >= VR_STEP_WAIT_MS) {
                if (++s->no_change >= VR_NO_CHANGE_LIMIT) stop(s, out, VR_STOP_NO_CHANGE);
                else decide(s, out, now);
            }
        }
        return;
    default:
        return;
    }
}
