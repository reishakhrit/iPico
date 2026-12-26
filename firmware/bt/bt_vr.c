// The phone volume ramp (IPICO-130).
#include "bt_internal.h"

#include "log.h"
#include "vol_ramp.h"

// Phone volume ramp with VolUp/VolDown (IPICO-130, decision of 2026-12-07). vol_adjusted_this_boot is in RAM (.bss):
// every reset (power, watchdog, bootsel) clears it, so the ramp runs at most once per power session.
static vr_t vr;
static bool vr_running;                    // a run is in progress
bool vr_sending;                    // the command being written is the run's own
static bool vol_adjusted_this_boot;
bool vr_a2dp_pending;               // A2DP is up for this connection and the run has not been decided yet
bool vol_cmds_ok;                   // the last command list had VolUp and VolDown (kept whether or not a run is going)
static uint32_t vr_a2dp_at;                // time of the A2DP event (the start budget runs from it)
static const char *vr_reason_name(vr_stop_t r) {
    switch (r) {
        case VR_STOP_DONE: return "done";
        case VR_STOP_BUDGET: return "budget";
        case VR_STOP_NO_COMMANDS: return "no-commands";
        case VR_STOP_NO_VALUE: return "no-value";
        case VR_STOP_ATT: return "att";
        case VR_STOP_NO_CHANGE: return "no-change";
        case VR_STOP_EXTERNAL: return "external-change";
        case VR_STOP_OTHER_CMD: return "other-command";
        case VR_STOP_DISCONNECT: return "disconnect";
        default: return "none";
    }
}

static void vr_emit(const vr_out_t *o) {
    if (o->log_start) log_line("MARK VOL ramp start value=%ld target=%ld", (long)vr.value, (long)vr.target);
    if (o->log_baseline)
        log_line("MARK VOL baseline value=%ld fallback=%d", (long)o->from, vr.baseline_fallback ? 1 : 0);
    if (o->log_step)
        log_line("MARK VOL step %s from=%ld to=%ld dt-ms=%lu step=%ld", o->to > o->from ? "up" : "down", (long)o->from,
                 (long)o->to, (unsigned long)o->dt_ms, (long)vr.step);
    if (o->send) {
        vr_sending = true;
        bt_send_command(o->send);
        vr_sending = false;
    }
    if (o->log_stop) {
        log_line("MARK VOL ramp stop reason=%s value=%ld steps=%lu", vr_reason_name(vr.reason), (long)vr.value,
                 (unsigned long)vr.steps);
        vr_running = false;
    }
}
void vr_feed(vr_event_t ev, int32_t value) {
    if (!vr_running) return;
    vr_out_t o;
    vr_event(&vr, ev, value, to_ms_since_boot(get_absolute_time()), &o);
    vr_emit(&o);
}

// A2DP established for this connection (a2dp/a2dp.c): the ramp starts only if the gate allows it (IPICO-130 decision).
// Checked at A2DP up, at AMS ready and at each tick until the decision: whichever comes second starts the run.
void vr_try_start(void) {
    if (!vr_a2dp_pending) return;
    vr_start_t d = vr_start_decision(vr_a2dp_pending, vol_adjusted_this_boot, st == ST_READY && (chars_found & 1),
                                     pending_cmd >= 0 || cmd_in_flight >= 0, vr_a2dp_at, to_ms_since_boot(get_absolute_time()));
    if (d == VR_START_WAIT) return;
    vr_a2dp_pending = false;
    if (d == VR_START_GO) {
        vol_adjusted_this_boot = true;
        vr_init(&vr, VR_TARGET_PERMILLE);
        vr.value = phone_volume;  // the last known value: used only as a fallback baseline
        vr_running = true;
        vr_feed(VR_EV_A2DP_UP, 0);
        vr_feed(VR_EV_COMMANDS, vol_cmds_ok ? 1 : 0);  // the list may have arrived before A2DP
        return;
    }
    log_line("MARK VOL ramp skipped reason=%s", d == VR_START_SKIP_ADJUSTED ? "already-this-boot"
             : d == VR_START_SKIP_BUSY ? "command-pending" : "not-ready");
}

void bt_vol_ramp_a2dp_up(void) {
    vr_a2dp_pending = true;
    vr_a2dp_at = to_ms_since_boot(get_absolute_time());
    vr_try_start();
}

void bt_vol_ramp_a2dp_down(void) {
    vr_a2dp_pending = false;
    if (vr_running) vr_feed(VR_EV_DISCONNECT, 0);
}
