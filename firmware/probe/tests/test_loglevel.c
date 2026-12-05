// Logging level tests (loglevel.c): pure function, no hardware.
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
    CHECK(got == want, "loglevel_of(\"%s\") = %u, waiting for %u", msg, got, want);
}

int main(void) {
    // 0. default level 0 (until the first loglevel_set)
    CHECK(loglevel_get() == 0, "Default level: %u, waiting for 0", loglevel_get());

    // 1. loglevel_of: level 2
    check_of("STAT ring buffer 12/256", 2);
    check_of("STAT ", 2);
    check_of("alive 1234", 2);
    check_of("AACDBG bitrate 256", 2);
    check_of("USB rx 04:0029", 2);

    // 1. loglevel_of: level 1
    check_of("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 1)", 1);
    check_of("MARK A2DP connection failed, status 0x08", 1);
    check_of("MARK A2DP phone offers SBC codec", 1);
    check_of("MARK A2DP sink is configured", 1);
    check_of("MARK BT AMS characteristics found", 1);

    // 1. loglevel_of: level 0 (head unit)
    check_of("MARK BT AMS 2/2 \"x\"", 0);
    check_of("CMD ok quiet=1", 0);
    check_of("iap< 04:0029", 0);
    check_of("MARK CTRL track 3", 0);
    check_of("REC ===== report: recording was stopped; uptime at failure 100 ms =====", 0);
    check_of("MARK WATCHDOG reset", 0);
    check_of("MARK A2DP phone connection established", 0);

    // 2. loglevel_pass at 0: auto-connect repeats are only the first failure
    loglevel_set(0);
    CHECK(loglevel_get() == 0, "loglevel_set(0): level %u", loglevel_get());
    CHECK(loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 1)"), "0 level: the first repeat must pass");
    CHECK(!loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 2)"), "0 level: second repeat must be suppressed");
    CHECK(!loglevel_pass("MARK A2DP connection failed, status 0x08"), "0 level: “failed” after suppression — suppressed");
    CHECK(!loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 3)"), "0 level: repeat before “installed” suppressed");
    CHECK(loglevel_pass("MARK A2DP phone connection established"), "0 level: \"installed\" passes");
    CHECK(loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 1)"), "0 level: after “installed” the first repeat passes again");
    CHECK(!loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 2)"), "0 level: second one suppressed again");

    // 2. level 0: strings of levels 1 and 2 do not pass, level 0 passes
    CHECK(!loglevel_pass("MARK A2DP phone offers SBC codec"), "0 level: “phone offers” (1 level) does not pass");
    CHECK(!loglevel_pass("MARK BT AMS characteristics found"), "0 level: “AMS characteristics” (1 level) does not pass");
    CHECK(!loglevel_pass("STAT ring buffer 12/256"), "0 level: STAT does not pass");
    CHECK(!loglevel_pass("alive 1234"), "0 level: alive does not pass");
    CHECK(loglevel_pass("MARK BT AMS 2/2 \"x\""), "0 level: AMS event passes");
    CHECK(loglevel_pass("CMD ok quiet=1"), "0 level: command passes");
    CHECK(loglevel_pass("MARK WATCHDOG reset"), "0 level: WATCHDOG passes");

    // 3. loglevel_set resets repeat suppression state
    loglevel_set(0);
    CHECK(loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 1)"), "reset: first repeat after loglevel_set passes");
    CHECK(!loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 2)"), "reset: second repeat suppressed");
    loglevel_set(0);
    CHECK(loglevel_pass("MARK A2DP connection failed, status 0x08"), "reset again: first failure passes again");

    // 4. level 1: levels 0 and 1 pass, all repeats; level 2 does not
    loglevel_set(1);
    CHECK(loglevel_get() == 1, "loglevel_set(1): level %u", loglevel_get());
    CHECK(loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 1)"), "1 level: repeat 1 passes");
    CHECK(loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 2)"), "1 level: repeat 2 passes");
    CHECK(loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 3)"), "1 level: repeat 3 passes");
    CHECK(loglevel_pass("MARK A2DP connection failed, status 0x08"), "1 level: \"failed\" passes");
    CHECK(loglevel_pass("MARK A2DP phone offers SBC codec"), "1 level: “phone offers” passes");
    CHECK(loglevel_pass("MARK BT AMS 2/2 \"x\""), "1 level: 0 level passes");
    CHECK(!loglevel_pass("STAT ring buffer 12/256"), "1 level: STAT does not pass");
    CHECK(!loglevel_pass("USB rx 04:0029"), "1 level: USB does not pass");

    // 5. level 2: everything passes
    loglevel_set(2);
    CHECK(loglevel_get() == 2, "loglevel_set(2): level %u", loglevel_get());
    CHECK(loglevel_pass("STAT ring buffer 12/256"), "2 level: STAT passes");
    CHECK(loglevel_pass("alive 1234"), "2 level: alive passes");
    CHECK(loglevel_pass("AACDBG bitrate 256"), "2 level: AACDBG passes");
    CHECK(loglevel_pass("USB rx 04:0029"), "2 level: USB passes");
    CHECK(loglevel_pass("MARK A2DP Autoconnection to 0x0041: status 0x08 (attempt 2)"), "2 level: repeat passes");
    CHECK(loglevel_pass("MARK WATCHDOG reset"), "2 level: WATCHDOG passes");

    // 6. loglevel_set limits the level from above (2)
    loglevel_set(5);
    CHECK(loglevel_get() == 2, "loglevel_set(5): level %u, waiting for 2", loglevel_get());
    CHECK(loglevel_pass("STAT ring buffer 12/256"), "loglevel_set(5): STAT passes");

    // 7. return to 0: suppression state reset, STAT again fails
    loglevel_set(0);
    CHECK(loglevel_get() == 0, "loglevel_set(0) after 2: level %u", loglevel_get());
    CHECK(!loglevel_pass("STAT ring buffer 12/256"), "Return to 0: STAT does not pass");

    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("test_loglevel: all passed\n");
    return 0;
}
