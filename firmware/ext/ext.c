#include "ext_internal.h"

#include <stdio.h>
#include <string.h>

ext_player_t ext_player;
static ext_ctrl_fn ctrl_cb;
static uint64_t last_tick_us;
static uint64_t now_cache_us;  // the last time from ext_tick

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

void ctrl(const char *action, uint32_t arg) {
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
                // The final ACKs still owed belong to the mode that ends here (IPICO-210). The entries stay, without a reply:
                // the orders go on in car_order.c, and each completion must consume its own entry.
                memset(pend_cmds, PEND_SILENT, pend_n);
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
            return false;  // the rest (name, serial number…) — built-in answers of iap/iap_general.c
    }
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
    if (now_us - last_tick_us < 1000000) return;
    uint64_t dt = last_tick_us ? (now_us - last_tick_us) / 1000 : 0;
    last_tick_us = now_us;
    if (ext_player.state != 1) return;
    ext_player.pos_ms += (uint32_t)dt;
    if (ext_player.len_ms && ext_player.pos_ms > ext_player.len_ms) ext_player.pos_ms = ext_player.len_ms;
    if (ext_player.ext_mode) notify_pos(ctx);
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

void ext_set_track(iap_ctx_t *ctx, uint32_t index, uint32_t total) {
    ext_player.index = index;
    if (total) ext_player.total = total;
    ext_player.pos_ms = 0;
    if (ext_player.ext_mode) notify_track(ctx);  // the new title is stored by now: 27 01 once (IPICO-190)
}
