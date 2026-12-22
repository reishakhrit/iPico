// Rules of the flash crash log (see crash_rule.h).
#include "crash_rule.h"

#include <stdio.h>

#define CRASH_PC_NEAR 256u  // hangs whose last PC samples are closer than this are at the same place

static bool early(const crash_id_t *id) { return id->uptime_ms < CRASH_EARLY_MS; }

crash_verdict_t crash_rule_skip(const crash_id_t *cur, const crash_id_t *newest, const crash_id_t *older) {
    if (!early(cur) || !newest) return CRASH_WRITE;
    if (cur->fault)
        return cur->fault == newest->fault && cur->f_pc == newest->f_pc && cur->f_lr == newest->f_lr ? CRASH_SKIP_SAME
                                                                                                    : CRASH_WRITE;
    // the cap: hangs at changing places in a boot loop must not wear the flash either
    if (!newest->fault && early(newest) && older && !older->fault && early(older)) return CRASH_SKIP_EARLY;
    uint32_t dist = cur->pc > newest->pc ? cur->pc - newest->pc : newest->pc - cur->pc;
    return !newest->fault && dist < CRASH_PC_NEAR && cur->lr == newest->lr ? CRASH_SKIP_SAME : CRASH_WRITE;
}

uint32_t crash_rule_samples(char *b, size_t size, const uint32_t ring[CRASH_SAMPLES], uint32_t n) {
    uint32_t cnt = n < 8 ? n : 8, put = 0;
    size_t len = 0;
    if (size) b[0] = 0;
    for (; put < cnt && len < size; put++)
        len += (size_t)snprintf(b + len, size - len, "%lX ", (unsigned long)ring[(n - cnt + put) % CRASH_SAMPLES]);
    return put;
}
