#include "ext.h"

#include <stdio.h>
#include <string.h>

ext_player_t ext_player;
static ext_ctrl_fn ctrl_cb;

// Runtime setting for the answer to PlayControl 05/06/07 (a test setting for the car, IPICO-190; default stop, the mode that works on the radio):
// pos = 27 04 with the position; stop = 27 02 (after FF) or 27 03 (after REW) and nothing else; both = the stop, then 27 04.
// The stop code after 07 is the one that matches the last seek direction (05 = FF, 06 = REW).
static uint8_t seek_reply_mode = 1;  // 0 pos, 1 stop (default), 2 both
static uint8_t seek_dir;             // 0 none, 1 FF (05), 2 REW (06); reset after 07 and in ext_init
static uint64_t last_tick_us;
static uint64_t now_cache_us;  // the last time from ext_tick

// Track change on a car command: as in espod — ACK "executed" (06), and "ready" and 27 01 —
// when the new name (ext_set_track) arrives or after PENDING_MS.
// 04.12.2026: 3000 ms (bench measurements: the name arrives 0,88–1,11 s after the command; margin for players with a larger delay).
#define PENDING_MS 5000  // IPICO-190: the phone can take 3 to 4 s to send a new title (Spotify); the radio waits for the answer
static bool pend;
static uint8_t pend_cmd;
static uint64_t pend_deadline_us;
// While “executing”, title, artist, album requests from the car do not get old data
// (otherwise it remembers the old name under the new number and does not re-read it): the reply is sent when it arrives
// new name (ext_set_track → pending_finish) or on timeout PENDING_MS.
#define HOLD_TITLE 0x01
#define HOLD_ARTIST 0x02
#define HOLD_ALBUM 0x04
static bool hold;
static uint8_t hold_req;

// The order of GetAccessoryInfo requests after IdentifyDeviceLingoes (as in espod).
static const uint8_t acc_types[] = {0x00, 0x01, 0x04, 0x05, 0x06, 0x07};

void ext_init(ext_ctrl_fn ctrl) {
    memset(&ext_player, 0, sizeof(ext_player));
    seek_dir = 0;
    strcpy(ext_player.title, "Test");
    strcpy(ext_player.artist, "Pico");
    strcpy(ext_player.album, "Probe");
    strcpy(ext_player.genre, "Genre");
    ext_player.len_ms = 180000;
    ext_player.total = 10;  // too few: the car reads the titles of all tracks when getting acquainted (3000 — 2 minutes of “loading”)
    ext_player.repeat = 2;
    ctrl_cb = ctrl;
}

// ---------------------------------------------------------------- Sending

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

// Reply of group 0x04: 04 00 <cmd> <data…>
static void send4(iap_ctx_t *c, uint8_t cmd, const uint8_t *d, size_t dn) {
    uint8_t b[8 + EXT_STR_MAX + 8];
    if (dn > sizeof(b) - 3) dn = sizeof(b) - 3;
    b[0] = 0x04;
    b[1] = 0x00;
    b[2] = cmd;
    if (dn) memcpy(b + 3, d, dn);
    iap_send_payload(c, b, 3 + dn);
}

static void ack4(iap_ctx_t *c, uint8_t status, uint8_t cmd) {
    const uint8_t d[3] = {status, 0x00, cmd};
    send4(c, 0x01, d, 3);
}

static void send4_str(iap_ctx_t *c, uint8_t cmd, const char *s) { send4(c, cmd, (const uint8_t *)s, strlen(s) + 1); }

static void send4_u32(iap_ctx_t *c, uint8_t cmd, uint32_t v) {
    uint8_t d[4];
    put32(d, v);
    send4(c, cmd, d, 4);
}

// Reply of group 0x00: 00 <cmd> <data…>
static void send0(iap_ctx_t *c, uint8_t cmd, const uint8_t *d, size_t dn) {
    uint8_t b[80];
    if (dn > sizeof(b) - 2) dn = sizeof(b) - 2;
    b[0] = 0x00;
    b[1] = cmd;
    if (dn) memcpy(b + 2, d, dn);
    iap_send_payload(c, b, 2 + dn);
}

static void ack0(iap_ctx_t *c, uint8_t status, uint8_t cmd) {
    const uint8_t d[2] = {status, cmd};
    send0(c, 0x02, d, 2);
}

static void notify_track(iap_ctx_t *c) {
    if (!ext_player.notify) return;
    uint8_t d[5] = {0x01};
    put32(d + 1, ext_player.index);
    send4(c, 0x27, d, 5);
}

static void notify_pos(iap_ctx_t *c) {
    if (!ext_player.notify) return;
    uint8_t d[5] = {0x04};
    put32(d + 1, ext_player.pos_ms);
    send4(c, 0x27, d, 5);
}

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
static void seek_reply(iap_ctx_t *c, uint8_t code) {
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

static void pending_start(iap_ctx_t *c, uint8_t cmd) {
    uint8_t d[6] = {0x06, cmd};  // ACK "executed": status 06, command (1 byte), wait time in ms
    put32(d + 2, PENDING_MS);
    send4(c, 0x01, d, 6);
    pend = true;
    hold = true;  // name requests wait for a new one (already accumulated hold_req are not reset)
    pend_cmd = cmd;
    pend_deadline_us = now_cache_us + (uint64_t)PENDING_MS * 1000;
}

static void ctrl(const char *action, uint32_t arg);

// Answer the deferred title, artist, album requests with the current (already new) data.
static void release_held(iap_ctx_t *c) {
    hold = false;
    uint8_t req = hold_req;
    hold_req = 0;
    if (req & HOLD_TITLE) send4_str(c, 0x21, ext_player.title);
    if (req & HOLD_ARTIST) send4_str(c, 0x23, ext_player.artist);
    if (req & HOLD_ALBUM) send4_str(c, 0x25, ext_player.album);
    if (req) ctrl("held", req);  // bt.c will record in the journal what requests were postponed
}

static void pending_finish(iap_ctx_t *c) {
    if (!pend) return;
    pend = false;
    release_held(c);
    ack4(c, 0x00, pend_cmd);
    notify_track(c);
}

static void ctrl(const char *action, uint32_t arg) {
    if (ctrl_cb) ctrl_cb(action, arg);
}

// ---------------------------------------------------------------- General (0x00) for MINI

static bool handle_general(iap_ctx_t *c, uint8_t cmd, const uint8_t *d, size_t dn) {
    switch (cmd) {
        case 0x13:  // IdentifyDeviceLingoes: ACK and immediately the first GetAccessoryInfo (further - according to the answers of 0x28)
            ack0(c, 0x00, 0x13);
            send0(c, 0x27, &acc_types[0], 1);
            return true;
        case 0x28: {  // RetAccessoryInfo: request the following type from the list
            if (dn < 1) return true;
            for (size_t i = 0; i + 1 < sizeof(acc_types); i++)
                if (acc_types[i] == d[0]) {
                    send0(c, 0x27, &acc_types[i + 1], 1);
                    break;
                }
            return true;
        }
        case 0x03: {  // RequestExtendedInterfaceMode
            uint8_t m = ext_player.ext_mode ? 1 : 0;
            send0(c, 0x04, &m, 1);
            return true;
        }
        case 0x05:  // EnterExtendedInterfaceMode
            ext_player.ext_mode = true;
            ack0(c, 0x00, 0x05);
            ctrl("ext_on", 0);
            return true;
        case 0x06:  // ExitExtendedInterfaceMode
            if (ext_player.ext_mode) {
                ext_player.ext_mode = false;
                ext_player.notify = false;
                ack0(c, 0x00, 0x06);
                ctrl("ext_off", 0);
            } else {
                ack0(c, 0x04, 0x06);
            }
            return true;
        case 0x09: {  // RequestiPodSoftwareVersion → 1.3.0
            const uint8_t v[3] = {0x01, 0x03, 0x00};
            send0(c, 0x0A, v, 3);
            return true;
        }
        case 0x0D: {  // RequestiPodModelNum → iPod 5.5G classic
            static const uint8_t m[] = {0x00, 0x0B, 0x00, 0x05, 'P', 'A', '1', '4', '6', 'F', 'D', 0x00};
            send0(c, 0x0E, m, sizeof(m));
            return true;
        }
        case 0x0F: {  // RequestLingoProtocolVersion
            if (dn < 1) return true;
            uint8_t minor = d[0] == 0x00 ? 0x06 : d[0] == 0x03 ? 0x05 : d[0] == 0x04 ? 0x0C : 0x00;
            const uint8_t v[3] = {d[0], 0x01, minor};
            send0(c, 0x10, v, 3);
            return true;
        }
        case 0x24: {  // GetiPodOptions → 8 zero bytes
            static const uint8_t z[8] = {0};
            send0(c, 0x25, z, 8);
            return true;
        }
        default:
            return false;  // the rest (name, serial number…) — built-in answers of iap.c
    }
}

// ---------------------------------------------------------------- Extended Interface (0x04)

static const char *record_name(uint8_t cat, uint32_t idx, char *buf, size_t bn) {
    switch (cat) {
        case 0x01: return "iPod";  // playlist
        case 0x02: return ext_player.artist;
        case 0x03: return ext_player.album;
        case 0x04: return ext_player.genre;
        case 0x05:
            if (idx == ext_player.index) return ext_player.title;
            snprintf(buf, bn, "Track %lu", (unsigned long)(idx + 1));
            return buf;
        default: return "--";
    }
}

static bool handle_ext(iap_ctx_t *c, uint8_t cmd, const uint8_t *d, size_t dn) {
    if (!ext_player.ext_mode) {
        ack4(c, 0x04, cmd);
        return true;
    }
    char buf[24];
    switch (cmd) {
        case 0x0C: {  // GetIndexedPlayingTrackInfo (type, index 4, chapter 2)
            if (dn < 1) break;
            uint8_t t = d[0];
            if (t == 0x00) {
                uint8_t r[11] = {0x00, 0, 0, 0, 0};
                put32(r + 5, ext_player.len_ms);
                r[9] = r[10] = 0;
                send4(c, 0x0D, r, 11);
            } else if (t == 0x01 || t == 0x05 || t == 0x06) {
                uint8_t r[2 + EXT_STR_MAX];
                const char *s = t == 0x05 ? ext_player.genre : t == 0x06 ? "" : ext_player.title;
                size_t l = strlen(s);
                r[0] = t;
                memcpy(r + 1, s, l + 1);
                send4(c, 0x0D, r, l + 2);
            } else if (t == 0x02) {
                const uint8_t r[] = {0x02, 0x00, 0x00, 0x00, 0x01, 0x01, 0x07, 0xD1, 0x01};
                send4(c, 0x0D, r, sizeof(r));
            } else {
                ack4(c, 0x04, cmd);
            }
            return true;
        }
        case 0x12: {  // RequestProtocolVersion → 1.12
            const uint8_t v[2] = {0x01, 0x0C};
            send4(c, 0x13, v, 2);
            return true;
        }
        case 0x14:  // RequestiPodName
            send4_str(c, 0x15, "iPod");
            return true;
        case 0x16:  // ResetDBSelection
        case 0x17:  // SelectDBRecord
        case 0x38:  // SelectSortDBRecord
        case 0x3B:  // ResetDBSelectionHierarchy
            ack4(c, 0x00, cmd);
            return true;
        case 0x18: {  // GetNumberCategorizedDBRecords
            uint32_t cnt = (dn >= 1 && d[0] == 0x05) ? ext_player.total : 1;
            send4_u32(c, 0x19, cnt);
            return true;
        }
        case 0x1A: {  // RetrieveCategorizedDatabaseRecords (category, start 4, count 4)
            if (dn < 9) break;
            uint8_t cat = d[0];
            uint32_t start = get32(d + 1), count = get32(d + 5);
            if (count > 16) count = 16;  // don't clog the queue
            for (uint32_t i = 0; i < count; i++) {
                uint8_t r[4 + EXT_STR_MAX + 1];
                const char *s = record_name(cat, start + i, buf, sizeof(buf));
                size_t l = strlen(s);
                put32(r, start + i);
                memcpy(r + 4, s, l + 1);
                send4(c, 0x1B, r, 4 + l + 1);
            }
            return true;
        }
        case 0x1C: {  // GetPlayStatus → duration, position, state
            uint8_t r[9];
            put32(r, ext_player.len_ms);
            put32(r + 4, ext_player.pos_ms);
            r[8] = ext_player.state;
            send4(c, 0x1D, r, 9);
            return true;
        }
        case 0x1E:  // GetCurrentPlayingTrackIndex
            send4_u32(c, 0x1F, ext_player.index);
            return true;
        case 0x20:  // GetIndexedPlayingTrackTitle
        case 0x22:  // …ArtistName
        case 0x24: {  // …AlbumName
            uint32_t idx = dn >= 4 ? get32(d) : ext_player.index;
            (void)idx;  // we know only the current song: we return its data for any number.
            if (hold) {  // track change in progress at the car's request: we will reply when the new name arrives
                hold_req |= cmd == 0x22 ? HOLD_ARTIST : cmd == 0x24 ? HOLD_ALBUM : HOLD_TITLE;
                return true;
            }
            const char *s = cmd == 0x22 ? ext_player.artist : cmd == 0x24 ? ext_player.album : ext_player.title;
            send4_str(c, (uint8_t)(cmd + 1), s);
            return true;
        }
        case 0x26:  // SetPlayStatusChangeNotification
            ext_player.notify = dn >= 1 ? d[0] != 0 : true;
            ack4(c, 0x00, cmd);
            return true;
        case 0x28:  // PlayCurrentSelection (index 4)
        case 0x37: {  // SetCurrentPlayingTrack (4 index)
            // Like a real iPod: the selected track immediately becomes current and plays.
            // title and artist will be inserted by the bridge (meta), the car gets 27 01.
            uint32_t idx = dn >= 4 ? get32(d) : 0;
            ext_player.index = idx;
            ext_player.pos_ms = 0;
            ext_player.state = 1;
            pending_start(c, cmd);  // “ready” — when the phone sends a new name
            ctrl("track", idx);
            return true;
        }
        case 0x29: {  // PlayControl
            if (dn < 1) break;
            uint8_t code = d[0];
            bool change = code == 0x03 || code == 0x08 || code == 0x04 || code == 0x09;
            if (change) pending_start(c, cmd);
            else ack4(c, 0x00, cmd);
            switch (code) {
                case 0x01: ext_player.prev_state = ext_player.state; ext_player.state = ext_player.state == 1 ? 2 : 1; ctrl("toggle", code); break;  // the phone knows its own state
                case 0x02: ext_player.state = 0; ctrl("stop", code); break;
                case 0x03:
                case 0x08:  // Next track (cyclic)
                    ext_player.index = ext_player.total ? (ext_player.index + 1) % ext_player.total : ext_player.index + 1;
                            ext_player.pos_ms = 0;
                    ext_player.state = 1;
                    ctrl("track", ext_player.index);
                    break;
                case 0x04:
                case 0x09:  // previous track
                    ext_player.index = ext_player.index ? ext_player.index - 1 : (ext_player.total ? ext_player.total - 1 : 0);
                            ext_player.pos_ms = 0;
                    ext_player.state = 1;
                    ctrl("track", ext_player.index);
                    break;
                case 0x0A: ext_player.state = 1; ctrl("play", code); break;
                case 0x0B: ext_player.state = 2; ctrl("pause", code); break;
                case 0x05:  // start fast forward
                case 0x06:  // start rewind
                case 0x07:  // end fast forward / rewind
                    // after the ACK (sent above) the position is reported at once, while notifications are on (IPICO-190)
                    ctrl("seek", code);
                    seek_reply(c, code);  // whatever the state: the radio seeks; see seek_reply()
                    break;
                default: ctrl("seek", code); break;
            }
            if (ext_player.state == 0 && ext_player.notify) {
                const uint8_t z = 0x00;
                send4(c, 0x27, &z, 1);
            }
            return true;
        }
        case 0x2C:  // GetShuffle
            send4(c, 0x2D, &ext_player.shuffle, 1);
            return true;
        case 0x2E:  // SetShuffle
            if (dn >= 1) ext_player.shuffle = d[0];
            ack4(c, 0x00, cmd);
            ctrl("shuffle", ext_player.shuffle);
            return true;
        case 0x2F:  // GetRepeat
            send4(c, 0x30, &ext_player.repeat, 1);
            return true;
        case 0x31:  // SetRepeat
            if (dn >= 1) ext_player.repeat = d[0];
            ack4(c, 0x00, cmd);
            ctrl("repeat", ext_player.repeat);
            return true;
        case 0x33:    // GetMonoDisplayImageLimits
        case 0x39: {  // GetColorDisplayImageLimits
            const uint8_t r[5] = {0, 0, 0, 0, 0x01};
            send4(c, (uint8_t)(cmd + 1), r, 5);
            return true;
        }
        case 0x35:  // GetNumPlayingTracks
            send4_u32(c, 0x36, ext_player.total);
            return true;
        default:
            ack4(c, 0x02, cmd);  // unsupported
            return true;
    }
    ack4(c, 0x04, cmd);  // short data
    return true;
}

bool ext_handle(iap_ctx_t *ctx, const uint8_t *p, size_t n) {
    if (n < 2) return false;
    if (p[0] == 0x00) return handle_general(ctx, p[1], p + 2, n - 2);
    if (p[0] == 0x04 && n >= 3) {
        if (p[1] != 0x00) {  // group 0x04 command numbers — 2 bytes, the high byte is always 00
            ack4(ctx, 0x02, p[2]);
            return true;
        }
        return handle_ext(ctx, p[2], p + 3, n - 3);
    }
    return false;
}

void ext_tick(iap_ctx_t *ctx, uint64_t now_us) {
    now_cache_us = now_us;
    if (pend && now_us >= pend_deadline_us) pending_finish(ctx);  // The name did not arrive — still “ready”
    if (now_us - last_tick_us < 1000000) return;
    uint64_t dt = last_tick_us ? (now_us - last_tick_us) / 1000 : 0;
    last_tick_us = now_us;
    if (ext_player.state != 1) return;
    ext_player.pos_ms += (uint32_t)dt;
    if (ext_player.len_ms && ext_player.pos_ms > ext_player.len_ms) ext_player.pos_ms = ext_player.len_ms;
    if (ext_player.ext_mode) notify_pos(ctx);
}

// A late artist or album of a track (IPICO-190): the radio asks again only after a track notification, so one is sent
// when no pending answer is open. The title itself notifies through ext_set_track.
void ext_text_updated(iap_ctx_t *ctx) {
    if (!pend && ext_player.ext_mode) notify_track(ctx);
}

void ext_set_text(char field, const char *text) {
    char *dst = field == 't' ? ext_player.title : field == 'a' ? ext_player.artist
              : field == 'l' ? ext_player.album : ext_player.genre;
    snprintf(dst, EXT_STR_MAX + 1, "%s", text);
}

void ext_set_len(uint32_t ms) { ext_player.len_ms = ms; }
void ext_set_pos(uint32_t ms) { ext_player.pos_ms = ms; }

void ext_set_state(iap_ctx_t *ctx, uint8_t state) {
    bool changed = ext_player.state != state;
    ext_player.state = state;
    if (changed && state == 0 && ext_player.notify && ext_player.ext_mode) {
        const uint8_t z = 0x00;
        send4(ctx, 0x27, &z, 1);
    }
}

void ext_track_settled(iap_ctx_t *ctx) {
    if (pend) pending_finish(ctx);  // the final ACK of the radio's Next/Previous, with the 27 01 that follows
}

void ext_set_track(iap_ctx_t *ctx, uint32_t index, uint32_t total) {
    ext_player.index = index;
    if (total) ext_player.total = total;
    ext_player.pos_ms = 0;
    if (pend) pending_finish(ctx);  // car waited: "ready" + 27 01 with a new name
    else if (ext_player.ext_mode) notify_track(ctx);
}
