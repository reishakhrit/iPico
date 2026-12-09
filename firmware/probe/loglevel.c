#include "loglevel.h"

#include <stdbool.h>
#include <string.h>

static uint8_t level;  // 0 by default (car)
static bool retry_shown;

void loglevel_set(uint8_t l) {
    level = l > LOG_LEVEL_MAX ? LOG_LEVEL_MAX : l;
    retry_shown = false;
}

uint8_t loglevel_get(void) { return level; }

const char *loglevel_name(uint8_t l) {
    return l == 0 ? "car" : l == 1 ? "field" : "bench";
}

static bool starts(const char *s, const char *p) { return strncmp(s, p, strlen(p)) == 0; }

static bool has(const char *s, const char *p) { return strstr(s, p) != NULL; }

// Auto-connection repeats: level 1 class; at level 0 only the first failure of a series passes (loglevel_pass).
static bool is_retry(const char *m) {
    return starts(m, "MARK A2DP Autoconnection") || starts(m, "MARK A2DP connection failed");
}

// Cumulative levels (decision on IPICO-60): 0 — faults and replies to typed commands (always printed);
// 1 — plus events; 2 — plus own lines (STAT, alive, AACDBG, USB, byte dumps, AUDIO status).
// A line that matches no rule is level 2 (default-deny): a new line is not in the car output by accident;
// tests/test_loglevel.c checks that the known strings are classified.
// A word in the text: w preceded by a space or the start, followed by a space, ':', ',' or the end. So "errors=0"
// (a counter) and "frames-ok" do not match "error", "failed" and the other failure words.
static bool has_word(const char *s, const char *w) {
    size_t n = strlen(w);
    for (const char *p = strstr(s, w); p; p = strstr(p + 1, w)) {
        if (p != s && p[-1] != ' ') continue;
        char after = p[n];
        if (after == ' ' || after == ':' || after == ',' || after == '.' || after == 0) return true;
    }
    return false;
}

// The text without the quoted parts: a title or artist in quotes (MARK BT AMS 2/2 "failed love") is data, not a failure.
static void unquoted(const char *s, char *out, size_t cap) {
    size_t k = 0;
    bool in = false;
    for (; *s && k + 1 < cap; s++) {
        if (*s == '"') in = !in;
        else if (!in) out[k++] = *s;
    }
    out[k] = 0;
}

uint8_t loglevel_of(const char *m) {
    // level 0: the boot banner, the level line, the replay marker, and the ramp stop for any reason except done
    if (starts(m, "====") || starts(m, "LOGLEVEL") || starts(m, "----")) return 0;
    if (starts(m, "MARK VOL ramp stop")) return starts(m, "MARK VOL ramp stop reason=done") ? 1 : 0;
    if (starts(m, "MARK VOL baseline")) return has(m, " fallback=1") ? 0 : 1;
    // replies to typed commands: always printed
    if (starts(m, "CMD") || starts(m, "STATUS") || starts(m, "HELP") || starts(m, "RULE") || starts(m, "DESC") ||
        starts(m, "SCAN") || starts(m, "PINS") || starts(m, "P22") || starts(m, "META") || starts(m, "REC"))
        return 0;
    if (is_retry(m)) return 1;
    // faults by prefix (checked before the own lines of level 2, which also begin with USB)
    if (starts(m, "ERROR") || starts(m, "USB ERROR") || starts(m, "LOG OVERFLOW") || starts(m, "MARK WATCHDOG") ||
        starts(m, "crash") || starts(m, "CRASHLOG") || starts(m, "USB TX QUEUE FULL"))
        return 0;  // CRASHLOG: the failure records in flash; USB TX QUEUE FULL: a dropped report (IPICO-187)
    // MARK lines that report an action that did not work (IPICO-187): the endpoint or the decoder was not created or did
    // not start, the AAC parameters or the phone's endpoint are not usable, the AMS service is missing
    if (starts(m, "MARK A2DP AAC: Endpoint not created") || starts(m, "MARK A2DP AAC: decoder did not start") ||
        starts(m, "MARK A2DP codec selection: AAC phone parameters are not suitable") ||
        starts(m, "MARK A2DP codec selection: phone does not have a suitable endpoint") || starts(m, "MARK BT no AMS service"))
        return 0;
    // own lines of level 2 come before the word rules: a counter such as errors=0 inside a STAT line is not a fault
    if (starts(m, "STAT summary")) return 1;  // the 60 s summary is an event line (IPICO-161)
    if (starts(m, "USB HID class request")) return 1;  // an unsupported request: an event worth seeing in a bug report (IPICO-187)
    if (starts(m, "STAT ") || starts(m, "alive ") || starts(m, "AACDBG") || starts(m, "USB ") || starts(m, "TRACE") ||
        starts(m, "SERIAL") || starts(m, "AUDIO ") || starts(m, "{") || starts(m, "}"))
        return 2;
    // ATT status: 0x00 is an accepted write (event); anything else is a refusal (fault)
    if (starts(m, "MARK BT ATT status")) return starts(m, "MARK BT ATT status 0x00") ? 1 : 0;
    // failure words only in MARK lines, as words, outside quotes; the AMS entity lines (titles, artists, volume) are events
    // (an AMS entity value line "MARK BT AMS <entity>/<attr> ..." is data; "MARK BT AMS response ..." is not)
    bool ams_value = starts(m, "MARK BT AMS ") && m[12] >= '0' && m[12] <= '9';
    if (starts(m, "MARK ") && !ams_value) {
        char plain[256];
        unquoted(m, plain, sizeof plain);
        if (has_word(plain, "error") || has_word(plain, "failed") || has_word(plain, "rejected") ||
            has_word(plain, "overflow"))
            return 0;
    }
    // events; the boot script lines (BOOT), the A2DP stream line and the BT state line (IPICO-187)
    if (starts(m, "MARK ") || starts(m, "iap") || starts(m, "EXT ") || starts(m, "BOOT") || starts(m, "A2DP stream=") ||
        starts(m, "BT state="))
        return 1;
    return 2;
}

bool loglevel_pass(const char *m) {
    if (starts(m, "MARK A2DP phone connection established")) retry_shown = false;
    if (is_retry(m)) {  // repeats: at level 0 only the first failure of a series
        if (level == 0) {
            if (retry_shown) return false;
            retry_shown = true;
        }
        return true;
    }
    return loglevel_of(m) <= level;
}
