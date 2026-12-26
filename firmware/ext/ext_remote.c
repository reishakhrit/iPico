// Extended Interface (lingo 0x04): the commands of the radio.
#include "ext_internal.h"

#include <stdio.h>
#include <string.h>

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

bool handle_ext(iap_ctx_t *c, uint8_t cmd, const uint8_t *d, size_t dn) {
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
            if (idx < ext_player.total) {  // outside the list the player state stays; the order module answers (IPICO-206)
                ext_player.index = idx;
                ext_player.pos_ms = 0;
                ext_player.state = 1;
            }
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
                case 0x08:  // Next: the board decides the number (IPICO-191); the index is not changed here
                    ext_player.pos_ms = 0;
                    ext_player.state = 1;
                    ctrl("next", 0);
                    break;
                case 0x04:
                case 0x09:  // previous: "to the start of the track" (IPICO-191); bt/ decides restart or back one track
                    ext_player.state = 1;
                    ctrl("restart", 0);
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
