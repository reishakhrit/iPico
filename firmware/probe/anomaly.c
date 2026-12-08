#include "anomaly.h"

#include <string.h>

void anomaly_init(anomaly_t *a) { memset(a, 0, sizeof *a); }

bool anomaly_step(anomaly_t *a, uint32_t under, uint32_t over, uint32_t now_ms, anomaly_out_t *out) {
    memset(out, 0, sizeof *out);
    if (!a->started) {  // first call: record the counters, nothing has happened yet
        a->started = true;
        a->last_under = under;
        a->last_over = over;
        return false;
    }
    uint32_t du = under >= a->last_under ? under - a->last_under : under;
    uint32_t dov = over >= a->last_over ? over - a->last_over : over;
    a->last_under = under;
    a->last_over = over;
    bool gap_ok = !a->has_print || now_ms - a->last_print_ms >= ANOMALY_MIN_GAP_MS;
    uint32_t trig = 0;  // anomalies in this step (the ones that may print at once)
    if (du || dov) {
        bool quiet = !a->has_event || now_ms - a->last_event_ms >= ANOMALY_QUIET_MS;
        a->pend_under += du;
        a->pend_over += dov;
        trig = du + dov;
        a->has_event = true;
        a->last_event_ms = now_ms;
        // A first anomaly after a quiet period prints at once; otherwise at most one line per ANOMALY_MIN_GAP_MS.
        out->print = quiet || gap_ok;
    } else if (a->pend_under + a->pend_over && gap_ok) {
        out->print = true;  // held-back anomalies are reported at the next line time, even without a new one
    }
    if (out->print) {
        out->under = a->pend_under;
        out->over = a->pend_over;
        out->suppressed = a->pend_under + a->pend_over - trig;  // held back: all but the ones of this very step
        a->pend_under = 0;
        a->pend_over = 0;
        a->has_print = true;
        a->last_print_ms = now_ms;
    }
    return out->print;
}
