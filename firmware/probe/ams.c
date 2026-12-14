#include "ams.h"

#include <stdlib.h>
#include <string.h>

// Player registered once with all three attributes: a second write for the same entity may replace the first list (IPICO-190 hypothesis).
const uint8_t ams_sub_player[4] = {AMS_ENT_PLAYER, AMS_PLAYER_NAME, AMS_PLAYER_PLAYBACK_INFO, AMS_PLAYER_VOLUME};
const uint8_t ams_sub_queue[5] = {AMS_ENT_QUEUE, AMS_QUEUE_INDEX, AMS_QUEUE_COUNT, AMS_QUEUE_SHUFFLE, AMS_QUEUE_REPEAT};
const uint8_t ams_sub_track[5] = {AMS_ENT_TRACK, AMS_TRACK_ARTIST, AMS_TRACK_ALBUM, AMS_TRACK_TITLE,
                                  AMS_TRACK_DURATION};

#include "ams_translit.h"

static const char *map_cp(uint32_t cp) {
    if (cp >= 0xC0 && cp <= 0x24F) return tr_latin[cp - 0xC0];
    if (cp >= 0x400 && cp <= 0x45F) return tr_cyr[cp - 0x400];
    if (cp == 0x490) return "G";  // Ґ
    if (cp == 0x491) return "g";  // ґ
    if (cp >= 0x386 && cp <= 0x3CE) return tr_greek[cp - 0x386];
    if (cp >= 0x5D0 && cp <= 0x5EA) return tr_hebrew[cp - 0x5D0];
    if (cp >= 0x10D0 && cp <= 0x10F6) return tr_georgian[cp - 0x10D0];     // Georgian (mkhedruli)
    if (cp >= 0x1C90 && cp <= 0x1CB6) return tr_georgian_up[cp - 0x1C90];  // Georgian (mtavruli, capital)
    if (cp >= 0x591 && cp <= 0x5C7) return "";   // Hebrew vowel marks
    if (cp >= 0x300 && cp <= 0x36F) return "";   // combining diacritics
    if (cp == 0xB7 || cp == 0x2022) return "-";  // «·», «•»
    if (cp == 0x2018 || cp == 0x2019 || cp == 0xB4) return "'";
    if (cp == 0x201C || cp == 0x201D || cp == 0xAB || cp == 0xBB) return "\"";
    if (cp == 0x2013 || cp == 0x2014 || cp == 0x2010) return "-";
    if (cp == 0x2026) return "...";
    if (cp == 0xA0 || cp == 0x2009 || cp == 0x202F) return " ";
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
        // gcc -fanalyzer (16) reports "stack-based buffer over-read" here (IPICO-168). False positive: one[] is {c, 0} and
        // one[0] is never 0 (a printable character or ' '), so the loop stops at one[1] and never reads one[2].
        // An ASan and UBSan run over all first bytes and tails gives no error.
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

// Player Volume: decimal text "0.0".."1.0" → permille 0..1000 (clamped). -1 when the whole text is not a number:
// the form is [sign] digits [ "." digits ], with a dot (not a comma), digits after the dot, and nothing after the number.
static int volume_to_permille(const char *s) {
    const char *p = s;
    bool neg = false;
    if (*p == '+' || *p == '-') neg = *p++ == '-';
    bool digits = false;
    while (*p >= '0' && *p <= '9') p++, digits = true;
    if (*p == '.') {
        p++;
        bool frac = false;
        while (*p >= '0' && *p <= '9') p++, frac = true;
        if (!frac) return -1;  // "0." is incomplete
        digits = true;
    }
    if (!digits || *p) return -1;  // "x", "", "0,50", "1.0x"
    double v = strtod(s, NULL);
    if (neg) return -1;  // a negative volume is malformed, not silence
    if (v <= 0) return 0;
    if (v >= 1.0) return 1000;
    return (int)(v * 1000.0 + 0.5);
}

bool ams_parse_update(const uint8_t *v, size_t n, ams_update_t *u) {
    if (n < 3) return false;
    memset(u, 0, sizeof(*u));
    u->permille = -1;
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
    } else if (u->entity == AMS_ENT_PLAYER && u->attr == AMS_PLAYER_VOLUME) {
        u->permille = u->truncated ? -1 : volume_to_permille(u->text);  // a trimmed value is not trusted
    } else if (u->entity == AMS_ENT_QUEUE && (u->attr == AMS_QUEUE_INDEX || u->attr == AMS_QUEUE_COUNT)) {
        u->number = (uint32_t)strtoul(u->text, NULL, 10);
    }
    return u->entity <= AMS_ENT_TRACK;
}

// Trimmed view of a title: the first character and the length without the spaces at both ends.
static const char *title_trim(const char *s, size_t *len) {
    while (*s == ' ' || *s == '\t') s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
    *len = n;
    return s;
}

bool title_is_new_track(const char *old_title, const char *new_title) {
    size_t an, bn;
    const char *a = title_trim(old_title, &an);
    const char *b = title_trim(new_title, &bn);
    if (an == bn && memcmp(a, b, an) == 0) return false;  // identical
    if (bn == 0) return false;                             // an empty new title says nothing
    if (an == 0) return true;                              // nothing stored yet (checked before the prefix rule)
    if (bn >= an && memcmp(b, a, an) == 0) return false;   // the new title extends the old one
    if (an >= bn && memcmp(a, b, bn) == 0) return false;   // the new title is a truncation of the old one
    return true;
}

bool toggle_is_echo(uint32_t now_ms, uint32_t last_stream_ms, bool has_stream) {
    return has_stream && (uint32_t)(now_ms - last_stream_ms) < 2000u;
}

uint32_t ams_est_position(uint32_t elapsed_ms, uint32_t info_time_ms, uint32_t now_ms, bool playing) {
    return playing ? elapsed_ms + (uint32_t)(now_ms - info_time_ms) : elapsed_ms;
}

// IPICO-191: the phone's position from 3500 ms on: its first Previous only restarts the track, so one more is needed.
#define AMS_RESTART_FROM_MS 3500u

int ams_cmd_plan(ams_radio_kind_t kind, int32_t diff, uint32_t t_forward, uint32_t pos_ms, ams_plan_dir_t *dir) {
    const int bump = pos_ms >= AMS_RESTART_FROM_MS ? 1 : 0;
    *dir = AMS_PLAN_NONE;
    if (kind == AMS_RADIO_START) {
        // to the start of the track: the phone's own steps forward are undone, and one more Previous restarts it from 3500 ms
        const int n = (int)t_forward + bump;
        if (n > 0) *dir = AMS_PLAN_PREV;
        return n;
    }
    if (diff == 0) return 0;  // the same number: nothing to send
    const int32_t m = diff;  // GOTO ignores T: the order's own diff is the whole plan (IPICO-191, car_order)
    if (m > 0) {
        *dir = AMS_PLAN_NEXT;
        return (int)m;
    }
    if (m == 0) return 0;
    *dir = AMS_PLAN_PREV;
    return (int)(-m) + bump;
}

bool ams_ignore_back_select(int32_t diff, bool have_27_01, uint32_t now_ms, uint32_t last_27_01_ms, bool already_ignored) {
    return diff < 0 && have_27_01 && !already_ignored && (uint32_t)(now_ms - last_27_01_ms) <= 500u;
}

