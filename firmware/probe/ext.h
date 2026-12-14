// Emulation of an iPod for the MINI head unit (Boost CD, Y-cable): General lingo exchange in the spirit of espod and
// Extended Interface (lingo 0x04) with a single “player” whose metadata is set from the console (meta).
// Response formats for martinroger/espod (MIT): https://github.com/martinroger/espod
// Hardware-independent (the clock is passed to ext_tick), checked on Mac: tests/test_ext.c.
#ifndef EXT_H
#define EXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "iap.h"

#define EXT_STR_MAX 64

typedef struct {
    char title[EXT_STR_MAX + 1];
    char artist[EXT_STR_MAX + 1];
    char album[EXT_STR_MAX + 1];
    char genre[EXT_STR_MAX + 1];
    uint32_t len_ms;
    uint32_t pos_ms;
    uint8_t state;  // 0 stop, 1 play, 2 pause
    uint8_t prev_state;  // the state before the last radio Toggle (restored when the toggle is dropped, IPICO-190)
    uint32_t index;
    uint32_t total;
    uint8_t shuffle;
    uint8_t repeat;
    bool notify;    // car has enabled notifications (0x26)
    bool ext_mode;  // car has enabled Extended Interface (0x05)
} ext_player_t;

extern ext_player_t ext_player;

// Car actions (PlayControl, etc.) — the line "MARK CTRL …" is written here.
typedef void (*ext_ctrl_fn)(const char *action, uint32_t arg);

void ext_init(ext_ctrl_fn ctrl);

// Built-in handler (connected as ctx->ext). true - packet processed.
// Lingo 0x00: exchange for MINI (0x13 + chain GetAccessoryInfo, 0x03/0x05/0x06, model, etc.);
// lingo 0x04: Extended Interface.
bool ext_handle(iap_ctx_t *ctx, const uint8_t *p, size_t n);

// Once per ~1 s during playback — a position notification (if the car has enabled them).
void ext_tick(iap_ctx_t *ctx, uint64_t now_us);

// From the console: update metadata; track — track change (27 01 notification).
void ext_set_text(char field, const char *text);  // 't' title, 'a' artist, 'l' album, 'g' genre
void ext_set_len(uint32_t ms);
void ext_set_pos(uint32_t ms);
void ext_set_state(iap_ctx_t *ctx, uint8_t state);
void ext_set_track(iap_ctx_t *ctx, uint32_t index, uint32_t total);
// The phone has settled a car Next or Previous (IPICO-190): the answer for the car is sent now, not after the timeout.
void ext_track_settled(iap_ctx_t *ctx);       // final ACK of the oldest owed radio command (completed order)
void ext_track_settled_last(iap_ctx_t *ctx); // final ACK of the newest owed radio command (arrival answered at once)
// Answer to PlayControl 05/06/07: "pos", "stop" or "both" (console command seekreply; default stop).
const char *ext_seek_reply_name(void);
bool ext_set_seek_reply(const char *name);

#endif
