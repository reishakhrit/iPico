// Logging level tests (loglevel.c), decision on IPICO-60 (2026-12-07): cumulative levels.
//   0 faults and replies to typed commands; 1 = 0 plus events; 2 = 1 plus own lines (STAT, alive, USB, dumps).
//   A line that matches no rule is level 2 (default-deny). Pure function, no hardware.
// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/loglevel.c firmware/probe/tests/test_loglevel.c
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loglevel.h"

static int failures;
#define CHECK(c, ...)                                                       \
    do {                                                                    \
        if (!(c)) {                                                         \
            failures++;                                                     \
            printf("FAIL %d: ", __LINE__);                                  \
            printf(__VA_ARGS__);                                            \
            printf("\n");                                                   \
        }                                                                   \
    } while (0)

static void check_of(const char *msg, uint8_t want) {
    uint8_t got = loglevel_of(msg);
    CHECK(got == want, "loglevel_of(\"%s\") = %u, want %u", msg, got, want);
}

int main(void) {
    // 0. default level is 0 (car)
    CHECK(loglevel_get() == 0, "default level: %u, want 0", loglevel_get());
    CHECK(strcmp(loglevel_name(0), "car") == 0, "name of 0 is car");
    CHECK(strcmp(loglevel_name(1), "field") == 0, "name of 1 is field");
    CHECK(strcmp(loglevel_name(2), "bench") == 0, "name of 2 is bench");

    // 1. replies to typed commands: level 0 at every level
    check_of("CMD ok quiet=1", 0);
    check_of("CMD> quiet on", 0);
    check_of("STATUS version 0.9 (test)", 0);
    check_of("HELP sound: aactest (diagnosis of decoder AAC)", 0);
    check_of("RULE 0 added", 0);
    check_of("DESC string", 0);
    check_of("SCAN total 3", 0);
    check_of("PINS I2S ok", 0);
    check_of("P22 open", 0);
    check_of("META title Test", 0);
    check_of("REC state: stopped", 0);

    // 2. faults: level 0
    check_of("ERROR AAC decoder", 0);
    check_of("USB ERROR setup", 0);
    check_of("LOG OVERFLOW dropped 12", 0);
    check_of("MARK WATCHDOG reset", 0);
    check_of("==== iPod probe probe_uni | version 0.9 (test) | build Dec  7 2026 | UART 115200 ====", 0);  // boot banner
    check_of("crash: hard fault at 0x1000", 0);
    check_of("MARK BT ATT status 0x08", 0);
    check_of("MARK BT AMS response to 4 (Prev): ATT status 0x00- phone rejected.", 0);
    check_of("MARK VOL command write failed (cmd 5): counted as refused", 0);
    check_of("MARK VOL ramp stop reason=external-change value=395 steps=2", 0);
    check_of("MARK VOL ramp stop reason=no-value value=-1 steps=0", 0);
    check_of("MARK VOL baseline value=541 fallback=1", 0);
    check_of("MARK A2DP connection failed, status 0x08", 1);  // first failure passes at 0 (loglevel_pass below)

    // 3. events: level 1 (not in the car output at level 0)
    check_of("LOGLEVEL 0 car", 0);   // decision: the LOGLEVEL line is shown at level 0 (faults list)
    check_of("MARK BT AMS 2/2 \"x\"", 1);
    check_of("MARK BT AMS 1/3 \"12\"", 1);
    check_of("MARK CTRL track 3", 1);
    check_of("MARK A2DP phone connection established", 1);
    check_of("MARK A2DP sink is configured", 1);
    check_of("MARK A2DP phone offers SBC codec", 1);
    check_of("MARK AMS phone volume=541 permille", 1);
    check_of("MARK AVRCP connected cid 0x0040", 1);
    check_of("MARK VOL ramp start value=395 target=900", 1);
    check_of("MARK VOL step up from=395 to=458 dt-ms=300 step=63", 1);
    check_of("MARK VOL ramp stop reason=done value=895 steps=8", 1);
    check_of("MARK VOL baseline value=541 fallback=0", 1);
    check_of("MARK VOL ramp skipped reason=already-this-boot", 1);
    check_of("iap< 04:0029 RequestRemoteUIMode len=0", 1);
    check_of("EXT ok", 1);
    check_of("STAT summary 60 s: packets=1200 lost=0 pauses>50 ms=0 longest-gap=12 ms underruns=0 overruns=0 frames-lost=0", 1);  // the 60 s summary (IPICO-125), keys of 3b7d11a
    check_of("iap: the line above repeated 5 more times", 1);                              // collapse count line
    // the replay marker is shown at every level (decision item 7): a fault-level line
    check_of("---- replay of the last 4 KB follows ----", 0);
    check_of("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 1)", 1);

    // 4. own lines: level 2 (byte dumps, detailed statistics)
    check_of("STAT ring buffer 12/256", 2);
    check_of("STAT radio loop 3", 2);
    check_of("alive 1234 log_dropped=0", 2);
    check_of("AACDBG bitrate 256", 2);
    check_of("USB rx 04:0029", 2);
    check_of("USB GET DESCRIPTOR", 2);
    check_of("TRACE AVDTP start", 2);
    check_of("SERIAL TX FIFO", 2);
    check_of("AUDIO peak=0 tone=0 ready=1 rate=44100 volume=100% gain=256/256", 2);
    check_of("{ FF 55 03 00 04 01 F8", 2);
    check_of("} FF 55 08 04 00 27 01 00", 2);

    // 5. default-deny: a line no rule knows is level 2 (not in the car output by accident)
    check_of("foo bar", 2);
    check_of("something new that nobody classified", 2);

    // 6. known firmware strings are not default-denied: none of the lines above falls to 2 unless it is an own line
    //    (checked by the list in section 4). Replies and faults never fall to 2.
    check_of("REC ===== report: recording was stopped; uptime at failure 100 ms =====", 0);

    // 7. pass at each level: a line passes when its level <= the output level
    loglevel_set(0);
    CHECK(loglevel_get() == 0, "loglevel_set(0): %u", loglevel_get());
    CHECK(loglevel_pass("CMD ok quiet=1"), "0 level: replies pass");
    CHECK(loglevel_pass("MARK WATCHDOG reset"), "0 level: faults pass");
    CHECK(loglevel_pass("MARK VOL ramp stop reason=external-change value=395 steps=2"), "0 level: ramp failure stop passes");
    CHECK(!loglevel_pass("MARK VOL ramp start value=395 target=900"), "0 level: ramp start (event) does not pass");
    CHECK(!loglevel_pass("MARK BT AMS 2/2 \"x\""), "0 level: AMS event does not pass");
    CHECK(!loglevel_pass("iap< 04:0029"), "0 level: decoded iAP does not pass");
    CHECK(!loglevel_pass("STAT ring buffer 12/256"), "0 level: STAT does not pass");
    CHECK(!loglevel_pass("foo bar"), "0 level: unknown line does not pass");

    // 8. auto-connect repeats at level 0: only the first failure of a series passes
    loglevel_set(0);
    CHECK(loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 1)"), "0 level: first repeat passes");
    CHECK(!loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 2)"), "0 level: second repeat suppressed");
    CHECK(!loglevel_pass("MARK A2DP connection failed, status 0x08"), "0 level: failure after suppression suppressed");
    CHECK(!loglevel_pass("MARK A2DP phone connection established"), "0 level: established is an event (1), not shown at 0");
    CHECK(loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 1)"), "0 level: after established, first repeat passes");

    // 9. level 1: events and faults pass, all repeats pass, own lines do not
    loglevel_set(1);
    CHECK(loglevel_get() == 1, "loglevel_set(1): %u", loglevel_get());
    CHECK(loglevel_pass("MARK BT AMS 2/2 \"x\""), "1 level: AMS event passes");
    CHECK(loglevel_pass("MARK VOL step up from=395 to=458 dt-ms=300 step=63"), "1 level: ramp step passes");
    CHECK(loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 2)"), "1 level: every repeat passes");
    CHECK(loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 3)"), "1 level: repeat 3 passes");
    CHECK(!loglevel_pass("STAT ring buffer 12/256"), "1 level: STAT does not pass");
    CHECK(!loglevel_pass("USB rx 04:0029"), "1 level: USB does not pass");
    CHECK(!loglevel_pass("{ FF 55 03"), "1 level: dumps do not pass");

    // 10. level 2: everything passes
    loglevel_set(2);
    CHECK(loglevel_pass("STAT ring buffer 12/256"), "2 level: STAT passes");
    CHECK(loglevel_pass("{ FF 55 03"), "2 level: dumps pass");
    CHECK(loglevel_pass("foo bar"), "2 level: unknown line passes (it is level 2)");

    // 11. loglevel_set limits the level to 2 and resets the repeat state
    loglevel_set(5);
    CHECK(loglevel_get() == 2, "loglevel_set(5): %u, want 2", loglevel_get());
    loglevel_set(0);
    CHECK(loglevel_get() == 0, "back to 0: %u", loglevel_get());
    CHECK(!loglevel_pass("STAT ring buffer 12/256"), "back to 0: STAT does not pass");

    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("test_loglevel: all passed\n");
    return 0;
}
