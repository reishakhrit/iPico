#ifndef LOGLEVEL_H
#define LOGLEVEL_H
// Logging levels (hardware-independent, checked on Mac: tests/test_loglevel.c).
// Cumulative (decision on IPICO-60): 0 — car (default): faults and replies to typed commands only.
// 1 — field: plus events (connections, commands and answers, AMS, A2DP, volume, decoded iAP, ramp steps).
// 2 — bench: plus own lines (STAT, alive, AACDBG, USB, byte dumps, AUDIO status). Unclassified lines are level 2.
#include <stdbool.h>
#include <stdint.h>

#define LOG_LEVEL_MAX 2

void loglevel_set(uint8_t level);
uint8_t loglevel_get(void);
const char *loglevel_name(uint8_t level);  // "car", "field" or "bench"
// Minimum level from which a line is printed (by the beginning of the text, without the time stamp).
uint8_t loglevel_of(const char *msg);
// Whether to print the line at the current level. At level 0 only the first failure of the auto-connection repeats passes,
// until the “connection with phone established” message arrives.
bool loglevel_pass(const char *msg);

#endif
