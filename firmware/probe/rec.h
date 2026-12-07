#ifndef REC_H
#define REC_H
// “Recorder” of hangs and failures: the data is kept in memory that the watchdog reset does not clear (.uninitialized_data).
// After the reboot, rec_init() prints a report on the previous launch; the “rec” command prints it again.
// Recording is enabled by the “rec on” command (off by default; permanent: “boot add rec on”, “boot save”).
// The hardware-failure handler always works: it saves registers and restarts Pico at once.
#include <stdbool.h>
#include <stdint.h>

void rec_init(bool wd_reset);                 // in main immediately after the banner
void rec_enable(bool on);
bool rec_enabled(void);
void rec_text(const char *s, uint32_t n);     // from log_line: a copy of the last 16 KB of the level-1 log (REC_TEXT in rec.c; the flash record keeps 3540 bytes)
void rec_mark(uint32_t id);                   // stage tag with time
void rec_pkt(uint32_t size, const uint8_t *head);  // frame that is going to the decoder now (before the call)
void rec_stream_start(void);                  // stream start
void rec_test(const char *what);              // Recorder check: “fault” — intentional hardware failure, “hang” — endless loop
void rec_crashlog_show(const char *arg);       // flash crash log: "" — list and the newest record, "N" — record number N, "clear" — erase
void rec_report(void);                        // report on the previous launch (if any) and status

#endif
