#include "loglevel.h"

#include <string.h>

static uint8_t level;  // 0 by default
static bool retry_shown;

void loglevel_set(uint8_t l) {
    level = l > LOG_LEVEL_MAX ? LOG_LEVEL_MAX : l;
    retry_shown = false;
}

uint8_t loglevel_get(void) { return level; }

static bool starts(const char *s, const char *p) { return strncmp(s, p, strlen(p)) == 0; }

static bool is_retry(const char *m) {
    return starts(m, "MARK A2DP Autoconnection") || starts(m, "MARK A2DP connection failed");
}

uint8_t loglevel_of(const char *m) {
    if (starts(m, "STAT ") || starts(m, "alive ") || starts(m, "AACDBG") || starts(m, "USB ")) return 2;
    if (starts(m, "MARK VOL ")) {  // volume ramp (IPICO-130): faults at level 0, events at level 1 (decision on IPICO-60)
        if (starts(m, "MARK VOL command write failed")) return 0;
        if (starts(m, "MARK VOL ramp stop reason=done")) return 1;
        if (starts(m, "MARK VOL ramp stop")) return 0;                 // a stop with a failure reason
        if (starts(m, "MARK VOL baseline") && strstr(m, " fallback=1")) return 0;  // baseline from the last value
        return 1;                                                       // start, baseline, steps, skipped
    }
    if (is_retry(m) || starts(m, "MARK A2DP phone offers") ||
        starts(m, "MARK A2DP sink is configured") || starts(m, "MARK BT AMS characteristics"))
        return 1;
    return 0;
}

bool loglevel_pass(const char *m) {
    if (starts(m, "MARK A2DP phone connection established")) retry_shown = false;
    if (level == 0 && is_retry(m)) {  // Repeats: at level 0 only the first failure
        if (retry_shown) return false;
        retry_shown = true;
        return true;
    }
    return loglevel_of(m) <= level;
}
