#ifndef LOGLEVEL_H
#define LOGLEVEL_H
// Logging levels (hardware-independent, checked on Mac: tests/test_loglevel.c).
// 0 — car (default): errors and failures, connections, commands of the head unit and the phone, AMS events, console responses.
// 1 – Extended info: plus auto-connection repeats, coordination details.
// 2 — debug: plus STAT every 10 s, alive, AACDBG, USB.
#include <stdbool.h>
#include <stdint.h>

#define LOG_LEVEL_MAX 2

void loglevel_set(uint8_t level);
uint8_t loglevel_get(void);
// Minimum level from which a line is printed (by the beginning of the text, without the time stamp).
uint8_t loglevel_of(const char *msg);
// Whether to print the line at the current level. At level 0 only the first failure of the auto-connection repeats passes,
// until the “connection with phone established” message arrives.
bool loglevel_pass(const char *msg);

#endif
