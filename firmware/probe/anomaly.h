// Audio buffer anomaly lines (IPICO-125): pure decision, no hardware, tested on the host (tests/test_anomaly.c).
// The caller feeds the cumulative underrun and overrun counters of the audio ring and the time; anomaly_step says
// whether to print a line now. The line starts with "MARK AUDIO buffer anomaly", i.e. level 1 (events).
#ifndef ANOMALY_H
#define ANOMALY_H

#include <stdbool.h>
#include <stdint.h>

#define ANOMALY_QUIET_MS 30000u    // after this long without an anomaly, the next one prints at once
#define ANOMALY_MIN_GAP_MS 10000u  // otherwise at most one line per this time, with the count of the suppressed ones

typedef struct {
    bool started;                    // the counters were seen once (the first call only records them)
    bool has_event, has_print;       // an anomaly was seen / a line was printed
    uint32_t last_under, last_over;  // last seen cumulative counters
    uint32_t last_event_ms;          // time of the last anomaly (valid if has_event)
    uint32_t last_print_ms;          // time of the last printed line (valid if has_print)
    uint32_t pend_under, pend_over;  // anomalies not printed yet
} anomaly_t;

typedef struct {
    bool print;            // print one line now
    uint32_t under, over;  // anomalies in the line: since the last printed line
    uint32_t suppressed;   // anomalies of this line that were held back (not in the step that prints it)
} anomaly_out_t;

void anomaly_init(anomaly_t *a);
// Returns out->print. Counters going down (the ring was reset, e.g. by "pat off") take the new value as the change.
bool anomaly_step(anomaly_t *a, uint32_t under, uint32_t over, uint32_t now_ms, anomaly_out_t *out);

#endif
