// Golden test of the log levels (IPICO-161, lead review): real lines from the car sessions of 2026-12-06
// (logs/2026-12-06-ble-170944.log and -190014.log), one line of every class, with the level the decision on IPICO-60
// gives it. Lines marked (constructed) have the firmware's format but do not occur in those two logs.
// Track titles, artist names and device addresses are replaced; the structure of every line is unchanged.
// Two budget checks: at level 0 no line above 0 passes, and every level-0 line passes.
// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/loglevel.c firmware/probe/tests/test_loglevel_golden.c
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

typedef struct {
    const char *line;
    uint8_t want;     // the level the decision gives this line
} golden_t;

static const golden_t table[] = {
    // level 0: banner, level line, replay marker, faults, replies to typed commands
    {"==== iPod probe probe_uni | version 0.9 (test) | build Dec  6 2026 12:25:54 | UART 115200 | help — list of commands ====", 0},
    {"LOGLEVEL 0 (car)", 0},                                                          // (constructed)
    {"---- replay of the last 4 KB follows ----", 0},                                  // (constructed)
    {"CMD> quiet on", 0},
    {"CMD ok quiet=1", 0},
    {"STATUS mode=pl2303 respond=1 poke=0 quiet=1 rules=0 pending=0 boot=4 rx=770 tx=521 drop=0", 0},
    {"DESC pl2303 VID 067B PID 2303 bcdDevice 0300 bcdUSB 0110 iSerial=0 lines=01 delay=30 ms", 0},
    {"REC state: recording enabled; frames in stream 0; tags 0; samples 0", 0},
    {"MARK WATCHDOG reset", 0},                                                       // (constructed)
    {"ERROR AAC decoder: bad frame", 0},                                              // (constructed)
    {"MARK BT AMS response to 5 (VolUp): ATT status 0x08- phone rejected.", 0},       // (constructed, real format)
    {"MARK BT ATT status 0x08", 0},                                                   // (constructed)
    {"MARK VOL ramp stop reason=external-change value=395 steps=2", 0},               // (constructed)
    {"MARK VOL baseline value=541 fallback=1", 0},                                    // (constructed)

    // level 1: events (a success is an event, not a fault)
    {"MARK BT AMS response to 5 (VolUp): ATT status 0x00- accepted", 1},
    {"MARK BT ATT status 0x00", 1},                                                   // (constructed)
    {"MARK BT AMS 2/2 \"Track title\"", 1},
    {"MARK BT AMS 2/2 \"failed love\"", 1},                                           // a title with a failure word: an event
    {"MARK BT AMS 0/2 \"0.541107\"", 1},                                              // the AMS volume value line
    {"MARK BT AMS Available commands (7): 0=Play 3=Next 6=VolDown 2=Toggle 5=VolUp 1=Pause 4=Prev", 1},
    {"MARK AMS phone volume=541 permille", 1},
    {"MARK A2DP AAC offered to phone (seid 1)", 1},
    {"MARK CTRL ext_on 0", 1},
    {"MARK SET_LINE_CODING baud=115200 stop=0 parity=0 bits=8", 1},
    {"MARK AUDIO I2S started: DATA=GP9 BCK=GP10 LRCK=GP11, 44100 Hz, ring 8192 frames", 1},
    {"MARK BT on, address <address>, advertised as \"MINI iPod\"", 1},
    {"MARK VOL ramp start value=395 target=900", 1},                                  // (constructed)
    {"MARK VOL ramp stop reason=done value=895 steps=8", 1},                          // (constructed)
    {"MARK VOL baseline value=541 fallback=0", 1},                                    // (constructed)
    {"iap< 00:13 IdentifyDeviceLingoes len=12", 1},
    {"iap> 00:0C ReturniPodSerialNum trx=-0 len=9", 1},
    {"STAT summary 60 s: packets=1200 lost=0 pauses>50 ms=0 longest-gap=12 ms underruns=0 overruns=0 frames-lost=0", 1},

    // level 2: own lines (statistics, heartbeat, AAC debug, USB dumps, byte dumps)
    {"STAT AAC decoder: per-packet-us avg=3368 max=4998 load=6.5% frames-ok=194 errors=0 packing-errors=0 zeros=0", 2},
    {"STAT SBC decoder: per-packet-us avg=0 max=0 load=0.0% bad-frames=0 zeros=0 good=0", 2},
    {"STAT AAC packet sizes: max=0 bytes, >600=0, >800=0, >1000=0", 2},
    {"STAT ring: level=[10794..14715] adjustment=+0.161% underruns=0 overruns=0 frames-lost=0 jumps>4000=0 peak=9055 frequency=44100", 2},
    {"STAT radio (no): packets=0 (0.0/s) lost=0 interval-us avg=0 max=0 pauses>50 ms=0 frames per packet=0.0 bytes per s=0", 2},
    {"STAT total since stream start (10 s): packets=0 lost=0 (0.000%) pauses>50 ms=0 longest-pause=0 ms", 2},
    {"STAT loop: passes=1072822 avg-us=9 max-us=42894 pauses>20 ms=1", 2},
    {"alive mode=pl2303 mounted=1 rx=776 tx=528 tx_dropped=0 log_dropped=0", 2},
    {"AUDIO peak=0 tone=0 ready=1 rate=44100 volume=100% gain=256/256 level=-599508 active=0 in=0 underruns=0 overruns=0 adjustment=+0.000%", 2},
    {"AACDBG packet 54 bytes, frame 32 bytes, decoder response 1024, header: 80 60 00 01 01 EA 75 5E | 20 66 00 01 98 00 0D E1", 2},
    {"{ 55", 2},
    {"} FF 55 08 04 00 27 01 00 00 00 09 C3", 2},
    {"USB SET descriptor ok", 2},                                                     // (constructed)
    // IPICO-187: lines that were level 2 by default-deny (no rule matched). Strings from the log_catalog.py table on
    // master 6e0ad76, with realistic values. None of these occurs in the 06.12 logs (the older logs are in Russian),
    // so they are (constructed). The expected levels are the owner-approved proposal; loglevel.c changes after these rows.
    {"CRASHLOG recordings in flash: 2 (from 1)", 0},                                  // (constructed) a fault record: level 0
    {"CRASHLOG No.3: uptime 4521330 ms, Hardware failure PC=0x10013AB4", 0},          // (constructed)
    {"CRASHLOG No.3: uptime 4521330 ms, hang / watchdog PC=0x10013AB4", 0},           // (constructed)
    {"CRASHLOG: no records", 0},                                                      // (constructed)
    {"BOOT is empty.", 1},                                                            // (constructed) boot script at start
    {"BOOT 0: ledcolor 0 255 0", 1},                                                  // (constructed)
    {"BOOT executes 3 strings", 1},                                                   // (constructed)
    {"BOOT in flash 4 strings", 1},                                                   // was default-deny (2): now an event
    {"BOOT: no script in flash", 1},                                                  // (constructed)
    {"MARK A2DP AAC: decoder did not start (0)", 0},                                  // (constructed) a fault: level 0 (lead decision, IPICO-187)
    {"MARK A2DP AAC: Endpoint not created", 0},                                       // (constructed) a fault: level 0 (lead decision, IPICO-187)
    {"USB TX QUEUE FULL, report dropped", 0},                                         // (constructed) a fault: level 0 (IPICO-187)
    {"USB HID class request 01 not supported -> STALL", 1},                           // (constructed) an event: level 1 (IPICO-187)
    {"MARK A2DP AAC: decoder did not start, disconnecting; next is SBC", 0},          // (constructed) a fault: level 0 (IPICO-187)
    {"MARK A2DP codec selection: AAC phone parameters are not suitable, use SBC", 0},  // (constructed) a fault: level 0 (IPICO-187)
    {"MARK A2DP codec selection: phone does not have a suitable endpoint", 0},       // (constructed) a fault: level 0 (IPICO-187)
    {"MARK BT no AMS service on iPhone", 0},                                          // (constructed) a fault: level 0 (IPICO-187)
    {"A2DP stream=start codec=AAC AAC_ offered=1 cid=0x0041 44100 Hz channels=2 packets=120 bytes=38400 pcm-blocks=40", 1},  // (constructed)
    {"BT state=3 con=yes ams=yes autoplay=0 updates=6 index=0 log_mac=yes subscription=1 sent-to-log=6058", 1},             // (constructed)
};

#define N_TABLE ((int)(sizeof table / sizeof table[0]))

int main(void) {
    // 1. the level of every real line
    for (int i = 0; i < N_TABLE; i++) {
        uint8_t got = loglevel_of(table[i].line);
        CHECK(got == table[i].want, "loglevel_of(\"%.60s...\") = %u, want %u", table[i].line, got, table[i].want);
    }

    // 2. budget: a car run at level 0 shows the level-0 lines and none of the others
    loglevel_set(0);
    for (int i = 0; i < N_TABLE; i++) {
        bool pass = loglevel_pass(table[i].line);
        if (table[i].want == 0) {
            CHECK(pass, "level 0 must show: %.60s", table[i].line);
        } else {
            CHECK(!pass, "level 0 must NOT show level %u: %.60s", table[i].want, table[i].line);
        }
    }

    // 3. at level 1 the level 0 and 1 lines pass, level 2 does not
    loglevel_set(1);
    for (int i = 0; i < N_TABLE; i++) {
        bool pass = loglevel_pass(table[i].line);
        bool want = table[i].want <= 1;
        CHECK(pass == want, "level 1: %.60s passes=%d, want %d", table[i].line, (int)pass, (int)want);
    }

    // 4. at level 2 every line passes
    loglevel_set(2);
    for (int i = 0; i < N_TABLE; i++) {
        CHECK(loglevel_pass(table[i].line), "level 2 must show: %.60s", table[i].line);
    }

    loglevel_set(0);
    if (failures) {
        printf("%d failures in %d golden lines\n", failures, N_TABLE);
        return 1;
    }
    printf("test_loglevel_golden: all %d lines as the decision gives them\n", N_TABLE);
    return 0;
}
