#include "ams.h"

#include <stdlib.h>
#include <string.h>

const uint8_t ams_sub_player[3] = {AMS_ENT_PLAYER, AMS_PLAYER_NAME, AMS_PLAYER_PLAYBACK_INFO};
const uint8_t ams_sub_queue[3] = {AMS_ENT_QUEUE, AMS_QUEUE_INDEX, AMS_QUEUE_COUNT};
const uint8_t ams_sub_track[5] = {AMS_ENT_TRACK, AMS_TRACK_ARTIST, AMS_TRACK_ALBUM, AMS_TRACK_TITLE,
                                  AMS_TRACK_DURATION};

// Cyrillic U+0410..U+044F and the letter Yo → Latin
static const char *const cyr_upper[32] = {"A", "B", "V", "G", "D",  "E", "Zh", "Z",    "I", "Y", "K",
                                          "L", "M", "N", "O", "P",  "R", "S",  "T",    "U", "F", "Kh",
                                          "Ts", "Ch", "Sh", "Shch", "", "Y", "",  "E", "Yu", "Ya"};
static const char *const cyr_lower[32] = {"a", "b", "v", "g", "d",  "e", "zh", "z",    "i", "y", "k",
                                          "l", "m", "n", "o", "p",  "r", "s",  "t",    "u", "f", "kh",
                                          "ts", "ch", "sh", "shch", "", "y", "",  "e", "yu", "ya"};

// Latin 1 U+00C0..U+00FF → ASCII
static const char *const latin1[64] = {
    "A", "A", "A", "A", "Ae", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
    "D", "N", "O", "O", "O",  "O", "Oe", "x", "O", "U", "U", "U", "Ue", "Y", "Th", "ss",
    "a", "a", "a", "a", "ae", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o",  "o", "oe", "/", "o", "u", "u", "u", "ue", "y", "th", "y"};

static const char *map_cp(uint32_t cp) {
    if (cp >= 0x410 && cp <= 0x42F) return cyr_upper[cp - 0x410];
    if (cp >= 0x430 && cp <= 0x44F) return cyr_lower[cp - 0x430];
    if (cp == 0x401) return "E";
    if (cp == 0x451) return "e";
    if (cp == 0xB7) return "-";
    if (cp >= 0xC0 && cp <= 0xFF) return latin1[cp - 0xC0];
    if (cp == 0x2018 || cp == 0x2019) return "'";
    if (cp == 0x201C || cp == 0x201D) return "\"";
    if (cp == 0x2013 || cp == 0x2014) return "-";
    if (cp == 0x2026) return "...";
    if (cp == 0xB7 || cp == 0x2022) return "-";  // «·», «•»
    return "_";
}

size_t ams_to_ascii(const uint8_t *in, size_t n, char *out, size_t outmax) {
    size_t o = 0;
    if (!outmax) return 0;
    for (size_t i = 0; i < n && o + 1 < outmax;) {
        uint8_t c = in[i];
        const char *rep = NULL;
        char one[2] = {0, 0};
        if (c < 0x80) {
            one[0] = (c >= 0x20 && c < 0x7F) ? (char)c : ' ';
            rep = one;
            i++;
        } else {
            int len = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
            uint32_t cp = len == 2 ? (c & 0x1Fu) : len == 3 ? (c & 0x0Fu) : len == 4 ? (c & 0x07u) : 0;
            bool ok = len > 1 && i + (size_t)len <= n;
            for (int k = 1; ok && k < len; k++) {
                if ((in[i + k] & 0xC0) != 0x80) ok = false;
                else cp = cp << 6 | (in[i + k] & 0x3Fu);
            }
            rep = ok ? map_cp(cp) : "_";
            i += ok ? (size_t)len : 1;
        }
        for (; *rep && o + 1 < outmax; rep++) out[o++] = *rep;
    }
    out[o] = 0;
    return o;
}

// "1,1.0,123.456" → state and ms; "234.5" → ms
static uint32_t secs_to_ms(const char *s) {
    double v = strtod(s, NULL);
    return v > 0 ? (uint32_t)(v * 1000.0 + 0.5) : 0;
}

bool ams_parse_update(const uint8_t *v, size_t n, ams_update_t *u) {
    if (n < 3) return false;
    memset(u, 0, sizeof(*u));
    u->entity = v[0];
    u->attr = v[1];
    u->truncated = (v[2] & 0x01) != 0;
    u->state = -1;
    ams_to_ascii(v + 3, n - 3, u->text, sizeof(u->text));
    if (u->entity == AMS_ENT_PLAYER && u->attr == AMS_PLAYER_PLAYBACK_INFO) {
        // state, speed, position
        char *p = u->text;
        u->state = (int)strtol(p, &p, 10);
        if (*p == ',') p = strchr(p + 1, ',');
        u->ms = p && *p == ',' ? secs_to_ms(p + 1) : 0;
    } else if (u->entity == AMS_ENT_TRACK && u->attr == AMS_TRACK_DURATION) {
        u->ms = secs_to_ms(u->text);
    } else if (u->entity == AMS_ENT_QUEUE && (u->attr == AMS_QUEUE_INDEX || u->attr == AMS_QUEUE_COUNT)) {
        u->number = (uint32_t)strtoul(u->text, NULL, 10);
    }
    return u->entity <= AMS_ENT_TRACK;
}
