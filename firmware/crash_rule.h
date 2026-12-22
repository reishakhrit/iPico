#ifndef CRASH_RULE_H
#define CRASH_RULE_H
// Rules of the flash crash log (IPICO-207), without ARM code so that they are tested on the host.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CRASH_SAMPLES 16u      // size of the PC and LR sample rings of the recorder
#define CRASH_EARLY_MS 20000u  // a failure at a smaller uptime is an early one

// What identifies one failure.
typedef struct {
    uint32_t fault, f_pc, f_lr;  // hardware fault; all 0 for a hang or a watchdog reset
    uint32_t uptime_ms;          // uptime at failure
    uint32_t pc, lr;             // last sample, ring[(n - 1) % CRASH_SAMPLES]; 0 if there are no samples
} crash_id_t;

typedef enum {
    CRASH_WRITE,       // 0: write the record
    CRASH_SKIP_SAME,   // the same failure is already recorded
    CRASH_SKIP_EARLY,  // two early records without a hardware fault are already recorded; wins over CRASH_SKIP_SAME
} crash_verdict_t;

// The verdict for cur. newest and older are the two newest records in flash, NULL if absent.
crash_verdict_t crash_rule_skip(const crash_id_t *cur, const crash_id_t *newest, const crash_id_t *older);

// Puts the last (up to 8) samples of the ring into b, oldest first, "%lX " each; n is the total number of samples taken.
// Returns how many samples were put in; with 0 the string is empty.
uint32_t crash_rule_samples(char *b, size_t size, const uint32_t ring[CRASH_SAMPLES], uint32_t n);

#endif
