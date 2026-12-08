// Audio buffer anomaly lines (IPICO-125): pure decision, no hardware, tested on the host (tests/test_anomaly.c).
// The caller passes the cumulative underrun and overrun totals of the audio ring and the time. A line is printed for
// an event (a change of either total) when no line was printed in the last ANOMALY_MIN_GAP_MS (or none was printed yet);
// otherwise the event is counted as suppressed and reported in the next printed line.
#ifndef ANOMALY_H
#define ANOMALY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ANOMALY_MIN_GAP_MS 10000u  // at most one line per this time; a quiet period of at least this time prints at once

typedef struct {
    bool started;                    // the totals were seen once (the first call only records them)
    bool printed;                    // a line was printed (ANOMALY_MIN_GAP_MS counts from it)
    uint32_t last_ms;                // time of the last printed line (valid if printed)
    uint32_t under_last, over_last;  // last seen cumulative totals
    uint32_t pend_under, pend_over;  // changes since the last printed line
    uint32_t suppressed;             // events held back since the last printed line
} anomaly_t;

void anomaly_init(anomaly_t *a);
// Returns true and writes the line (NUL-terminated, at most cap bytes) when a line is printed. A total below the last
// seen one is a reset (the new total is the change). No event: false, nothing changes.
bool anomaly_check(anomaly_t *a, uint32_t now_ms, uint32_t underruns_total, uint32_t overruns_total, char *out,
                   size_t cap);

#endif
