// Answers that come later: the final ACKs owed for the radio's track commands and the reply to a seek.
#include "ext_internal.h"

#include <string.h>

// Runtime setting for the answer to PlayControl 05/06/07 (a test setting for the car, IPICO-190; default stop, the mode that works on the radio):
// pos = 27 04 with the position; stop = 27 02 (after FF) or 27 03 (after REW) and nothing else; both = the stop, then 27 04.
// The stop code after 07 is the one that matches the last seek direction (05 = FF, 06 = REW).
static uint8_t seek_reply_mode = 1;  // 0 pos, 1 stop (default), 2 both
uint8_t seek_dir;             // 0 none, 1 FF (05), 2 REW (06); reset after 07 and in ext_init
uint8_t pend_cmds[PEND_MAX];
uint8_t pend_n;

const char *ext_seek_reply_name(void) {
    return seek_reply_mode == 1 ? "stop" : seek_reply_mode == 2 ? "both" : "pos";
}

bool ext_set_seek_reply(const char *name) {
    if (!strcmp(name, "pos")) seek_reply_mode = 0;
    else if (!strcmp(name, "stop")) seek_reply_mode = 1;
    else if (!strcmp(name, "both")) seek_reply_mode = 2;
    else return false;
    return true;
}

// The answer after a seek command (IPICO-190). 05 and 06 only remember the direction; the stop code (27 02 after FF,
// 27 03 after REW) is sent at the end of the seek, 07, in modes stop and both. The position (27 04) is sent after each
// seek command in modes pos and both. Everything only with notifications on.
void seek_reply(iap_ctx_t *c, uint8_t code) {
    if (code == 0x05) seek_dir = 1;
    else if (code == 0x06) seek_dir = 2;
    if (ext_player.notify) {
        if (code == 0x07 && seek_dir != 0 && seek_reply_mode != 0) {
            const uint8_t stop_type = seek_dir == 1 ? 0x02 : 0x03;  // 02 after FF, 03 after REW
            send4(c, 0x27, &stop_type, 1);
        }
        if (seek_reply_mode != 1) notify_pos(c);
    }
    if (code == 0x07) seek_dir = 0;  // the seek is over
}

void pending_start(iap_ctx_t *c, uint8_t cmd) {
    uint8_t d[6] = {0x06, cmd};  // ACK "executed": status 06, command (1 byte), wait time in ms (none: no timeout)
    put32(d + 2, 0);
    send4(c, 0x01, d, 6);
    if (pend_n < PEND_MAX) pend_cmds[pend_n++] = cmd;  // the final ACK 00 is owed for it
}

// The final ACK 00 of the newest owed car track command (a command answered at its arrival: ignored, dropped, no-op).
void ext_track_settled_last(iap_ctx_t *ctx) {
    if (!pend_n) return;
    pend_n--;
    if (pend_cmds[pend_n] != PEND_SILENT) ack4(ctx, 0x00, pend_cmds[pend_n]);
}

// The final ACK 00 of the oldest car track command that is still owed (no other wait). Orders complete in arrival order, so
// each call settles the oldest unanswered command; its ACK carries that command's id (IPICO-191).
static void pending_finish(iap_ctx_t *c) {
    if (!pend_n) return;
    const uint8_t cmd = pend_cmds[0];
    for (uint8_t i = 1; i < pend_n; i++) pend_cmds[i - 1] = pend_cmds[i];
    pend_n--;
    if (cmd != PEND_SILENT) ack4(c, 0x00, cmd);
}

// The phone accepted (or refused) the car's track command: the radio's final ACK goes out now (IPICO-190).
void ext_track_settled(iap_ctx_t *ctx) {
    pending_finish(ctx);
}
