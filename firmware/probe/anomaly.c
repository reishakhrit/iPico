#include "anomaly.h"

#include <stdio.h>
#include <string.h>

void anomaly_init(anomaly_t *a) { memset(a, 0, sizeof *a); }

bool anomaly_check(anomaly_t *a, uint32_t now_ms, uint32_t underruns_total, uint32_t overruns_total, char *out,
                   size_t cap) {
    if (cap) out[0] = 0;
    if (!a->started) {  // first call: record the totals, nothing has happened yet
        a->started = true;
        a->under_last = underruns_total;
        a->over_last = overruns_total;
        return false;
    }
    uint32_t du = underruns_total >= a->under_last ? underruns_total - a->under_last : underruns_total;
    uint32_t dov = overruns_total >= a->over_last ? overruns_total - a->over_last : overruns_total;
    a->under_last = underruns_total;
    a->over_last = overruns_total;
    if (du == 0 && dov == 0) return false;  // no event: nothing changes
    a->pend_under += du;
    a->pend_over += dov;
    if (a->printed && now_ms - a->last_ms < ANOMALY_MIN_GAP_MS) {
        a->suppressed++;  // held back: reported in the next printed line
        return false;
    }
    // "MARK AUDIO anomaly: underrun x2, overrun x1 (total underrun 17, overrun 3, suppressed 4)"
    char parts[64] = "";
    if (a->pend_under) snprintf(parts, sizeof parts, "underrun x%lu", (unsigned long)a->pend_under);
    if (a->pend_over) {
        size_t k = strlen(parts);
        snprintf(parts + k, sizeof parts - k, "%soverrun x%lu", k ? ", " : "", (unsigned long)a->pend_over);
    }
    {
        char tail[48] = "";
        if (a->suppressed) snprintf(tail, sizeof tail, ", suppressed %lu", (unsigned long)a->suppressed);
        snprintf(out, cap, "MARK AUDIO anomaly: %s (total underrun %lu, overrun %lu%s)", parts,
                 (unsigned long)underruns_total, (unsigned long)overruns_total, tail);
    }
    a->pend_under = 0;
    a->pend_over = 0;
    a->suppressed = 0;
    a->printed = true;
    a->last_ms = now_ms;
    return true;
}
