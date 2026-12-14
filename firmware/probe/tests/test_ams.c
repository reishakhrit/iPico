// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/ams.c firmware/probe/tests/test_ams.c -o /tmp/test_ams
#include <stdio.h>
#include <string.h>

#include "ams.h"

// IPICO-190 (not in ams.h yet): true when new_title is a different track from old_title.
// Whitespace around the titles is ignored; an empty old title counts as a new track; an empty new title never does.
bool title_is_new_track(const char *old_title, const char *new_title);


// IPICO-190 (not in ams.h yet): true when a radio Toggle arrives right after the phone started the
// A2DP stream by itself (the phone resumed on its own; the Toggle would pause it). Window 2000 ms,
// wrap-safe unsigned subtraction.
bool toggle_is_echo(uint32_t now_ms, uint32_t last_stream_ms, bool has_stream);

// IPICO-190 (not in ams.h yet): the phone's position now: elapsed + (now - info_time) while playing, elapsed alone when paused.
// Unsigned subtraction, wrap-safe. elapsed_ms and info_time_ms come from the last PlaybackInfo.
uint32_t ams_est_position(uint32_t elapsed_ms, uint32_t info_time_ms, uint32_t now_ms, bool playing);

// IPICO-191 (not in ams.h yet): how the board reaches the radio's goal with AMS commands (pure function, see ams.c).
// START = PlayControl Previous ("to the start of the track"); GOTO = select of an index or PlayControl Next.
// The two enums below must be removed from this file once ams.h declares them.
typedef enum { AMS_RADIO_START = 0, AMS_RADIO_GOTO = 1 } ams_radio_kind_t;
typedef enum { AMS_PLAN_NONE = 0, AMS_PLAN_NEXT = 1, AMS_PLAN_PREV = 2 } ams_plan_dir_t;
// Returns the number of AMS commands to send; *dir tells which one.
// diff = the radio's target minus R (the track the radio knows) in tracks; t_forward = T (how many times the phone went
// to the next track by itself after our last 27 01); pos_ms = P (estimated position of the track playing on the phone).
int ams_cmd_plan(ams_radio_kind_t kind, int32_t diff, uint32_t t_forward, uint32_t pos_ms, ams_plan_dir_t *dir);

// IPICO-191 (not in ams.h yet): true if a 'back' select (diff < 0) must be ignored. It arrives within 500 ms (inclusive)
// after our last 27 01 and no select was ignored for that 27 01 yet. Wrap-safe unsigned subtraction.
bool ams_ignore_back_select(int32_t diff, bool have_27_01, uint32_t now_ms, uint32_t last_27_01_ms, bool already_ignored);

// IPICO-191: placeholders so the test links before the implementation exists. The definitions in ams.c override them
// (weak symbols). The placeholders return values no rule produces, so the cases below fail on their assertions.
__attribute__((weak)) int ams_cmd_plan(ams_radio_kind_t kind, int32_t diff, uint32_t t_forward, uint32_t pos_ms,
                                       ams_plan_dir_t *dir) {
    (void)kind;
    (void)diff;
    (void)t_forward;
    (void)pos_ms;
    *dir = AMS_PLAN_NONE;
    return -1;
}
__attribute__((weak)) bool ams_ignore_back_select(int32_t diff, bool have_27_01, uint32_t now_ms,
                                                  uint32_t last_27_01_ms, bool already_ignored) {
    (void)diff;
    (void)have_27_01;
    (void)now_ms;
    (void)last_27_01_ms;
    (void)already_ignored;
    return false;
}

static int failures;
#define CHECK(c, ...)                              \
    do {                                           \
        if (!(c)) {                                \
            failures++;                            \
            printf("FAIL %d: ", __LINE__);         \
            printf(__VA_ARGS__);                   \
            printf("\n");                          \
        }                                          \
    } while (0)

static bool upd(const char *hdr3, const char *val, ams_update_t *u) {
    uint8_t b[128];
    memcpy(b, hdr3, 3);
    size_t l = strlen(val);
    memcpy(b + 3, val, l);
    return ams_parse_update(b, 3 + l, u);
}

// IPICO-191: one ams_cmd_plan case: the count and the direction must both match.
static void plan_case(const char *name, ams_radio_kind_t kind, int32_t diff, uint32_t t, uint32_t pos, int want_n,
                      ams_plan_dir_t want_dir) {
    ams_plan_dir_t d = AMS_PLAN_NONE;
    int n = ams_cmd_plan(kind, diff, t, pos, &d);
    CHECK(n == want_n && d == want_dir, "%s: got %d, dir %d; want %d, dir %d", name, n, (int)d, want_n, (int)want_dir);
}

int main(void) {
    char o[80];
    ams_to_ascii((const uint8_t *)"Тимур Шаов", strlen("Тимур Шаов"), o, sizeof(o));
    CHECK(!strcmp(o, "Timur Shaov"), "Cyrillic: %s", o);
    ams_to_ascii((const uint8_t *)"Großstadtmärchen – Ёж", strlen("Großstadtmärchen – Ёж"), o, sizeof(o));
    CHECK(!strcmp(o, "Grossstadtmaerchen - Ezh"), "Latin/dash/Ё: %s", o);
    ams_to_ascii((const uint8_t *)"Emoji \xF0\x9F\x8E\xB5!", 11, o, sizeof(o));
    CHECK(!strcmp(o, "Emoji _!"), "4-byte: %s", o);
    ams_to_ascii((const uint8_t *)"bad \xD0", 5, o, sizeof(o));
    CHECK(!strcmp(o, "bad _"), "broken UTF-8: %s", o);
    char small[6];
    ams_to_ascii((const uint8_t *)"Щщщщ", strlen("Щщщщ"), small, sizeof(small));
    CHECK(strlen(small) == 5, "length limit: %s", small);

    ams_to_ascii((const uint8_t *)"Chciałbym Łódź Żółć", strlen("Chciałbym Łódź Żółć"), o, sizeof(o));
    CHECK(!strcmp(o, "Chcialbym Lodz Zolc"), "Polish: %s", o);
    ams_to_ascii((const uint8_t *)"Їжак Ґанок şeker ğ", strlen("Їжак Ґанок şeker ğ"), o, sizeof(o));
    CHECK(!strcmp(o, "Yizhak Ganok seker g"), "Ukrainian/Turkish: %s", o);
    ams_to_ascii((const uint8_t *)"Σωκράτης", strlen("Σωκράτης"), o, sizeof(o));
    CHECK(!strcmp(o, "Sokratis"), "Greek: %s", o);
    ams_to_ascii((const uint8_t *)"שלום", strlen("שלום"), o, sizeof(o));
    CHECK(!strcmp(o, "shlvm"), "Hebrew: %s", o);
    // Georgian: mhedruli (lowercase per tr_georgian), mtavruli (uppercase per tr_georgian_up), composite letters
    ams_to_ascii((const uint8_t *)"ქართული", strlen("ქართული"), o, sizeof(o));
    CHECK(!strcmp(o, "kartuli"), "Georgian: %s", o);
    ams_to_ascii((const uint8_t *)"ᲥᲐᲠᲗᲣᲚᲘ", strlen("ᲥᲐᲠᲗᲣᲚᲘ"), o, sizeof(o));
    CHECK(!strcmp(o, "KARTULI"), "mtavruli: %s", o);
    ams_to_ascii((const uint8_t *)"Tbilisi - თბილისი_1", strlen("Tbilisi - თბილისი_1"), o, sizeof(o));
    CHECK(!strcmp(o, "Tbilisi - tbilisi_1"), "mixed Latin, dash, underscore: %s", o);
    ams_to_ascii((const uint8_t *)"ჟღშხძ", strlen("ჟღშხძ"), o, sizeof(o));
    CHECK(!strcmp(o, "zhghshkhdz"), "composite Georgian letters (ჟ ღ შ ხ ძ): %s", o);
    // An unknown symbol (U+2603, 3 bytes) gives a "_" and does not break adjacent symbols.
    ams_to_ascii((const uint8_t *)"a\xE2\x98\x83" "b", 5, o, sizeof(o));
    CHECK(!strcmp(o, "a_b"), "unknown U+2603: %s", o);

    ams_update_t u;
    CHECK(upd("\x00\x01\x00", "1,1.000,123.456", &u) && u.state == 1 && u.ms == 123456, "PlaybackInfo: %d %lu",
          u.state, (unsigned long)u.ms);
    CHECK(upd("\x00\x01\x00", "0,0.0,", &u) && u.state == 0 && u.ms == 0, "pause without position");
    CHECK(upd("\x02\x03\x00", "234.5", &u) && u.ms == 234500, "Duration");
    CHECK(upd("\x02\x02\x01", "Название", &u) && u.truncated && !strcmp(u.text, "Nazvanie"), "Title trimmed: %s",
          u.text);
    CHECK(upd("\x01\x00\x00", "17", &u) && u.number == 17, "Queue Index");
    uint8_t shortv[2] = {0, 1};
    CHECK(!ams_parse_update(shortv, 2, &u), "short notification");
    CHECK(!upd("\x09\x00\x00", "x", &u), "unknown entity");
    // IPICO-190: a title change is a new track only when the title really differs.
    // The phone sends the extended title ("... - Ruederich, Meggy, Marek") for the same track, so a
    // title that only extends or truncates the previous one must not count as a new track.
    CHECK(!title_is_new_track("Nadir", "Nadir"), "identical titles: not a new track");
    CHECK(!title_is_new_track("Top of the World - Marek Hemmann Remix",
                              "Top of the World - Marek Hemmann Remix - Ruederich, Meggy, Marek"),
          "new title extends the old one: same track");
    CHECK(!title_is_new_track("Top of the World - Marek Hemmann Remix - Ruederich, Meggy, Marek",
                              "Top of the World - Marek Hemmann Remix"),
          "new title is a truncation of the old one: same track");
    CHECK(!title_is_new_track("Nadir", "  Nadir  "), "whitespace around the new title is ignored");
    CHECK(!title_is_new_track("  Nadir\t", "Nadir"), "whitespace around the old title is ignored");
    CHECK(title_is_new_track("Nadir", "Telpyi Dym"), "different titles: new track");
    CHECK(title_is_new_track("Nadir", " Telpyi Dym "), "different titles with whitespace: new track");
    CHECK(title_is_new_track("", "Nadir"), "empty old title: new track");
    CHECK(!title_is_new_track("Nadir", ""), "empty new title: not a new track");
    // The exact pair from the log (1179-1202 s): the phone shows both forms for the same track.
    CHECK(!title_is_new_track("Top of the World - Marek Hemmann Remix",
                              "Top of the World - Marek Hemmann Remix - Ruederich, Meggy, Marek"),
          "log pair, forward: same track");
    CHECK(!title_is_new_track("Top of the World - Marek Hemmann Remix - Ruederich, Meggy, Marek",
                              "Top of the World - Marek Hemmann Remix"),
          "log pair, back: same track");
    // IPICO-190: a radio Toggle within 2000 ms after the phone started the stream by itself is an echo.
    CHECK(toggle_is_echo(1270, 1000, true), "270 ms after the stream start: echo");
    CHECK(toggle_is_echo(2999, 1000, true), "1999 ms after the stream start: echo");
    CHECK(!toggle_is_echo(3000, 1000, true), "2000 ms after the stream start: not an echo");
    CHECK(!toggle_is_echo(13000, 1000, true), "12000 ms after the stream start: not an echo");
    CHECK(!toggle_is_echo(1000, 0, false), "no stream event: not an echo");
    CHECK(!toggle_is_echo(5000, 5000, false), "no stream event, same ms: not an echo");
    CHECK(toggle_is_echo(5000, 5000, true), "same ms as the stream start: echo");
    CHECK(toggle_is_echo(5, 0xFFFFFFF0u, true), "wrap: 21 ms after a stream start just before the counter wrapped: echo");
    CHECK(!toggle_is_echo(0xFFFFFFF0u, 5, true), "toggle at 0xFFFFFFF0 ms, stream start at 5 ms (the other way round): far apart, not an echo");
    // IPICO-190 estimated position: elapsed from PlaybackInfo, plus the time since it while playing.
    CHECK(ams_est_position(1000, 100, 1100, true) == 2000, "playing: 1000 at t=100, now 1100 -> 2000");
    CHECK(ams_est_position(1000, 100, 1100, false) == 1000, "paused: 1000 at t=100, now 1100 -> 1000");
    CHECK(ams_est_position(1000, 100, 100, true) == 1000, "playing, no time since the info: 1000");
    CHECK(ams_est_position(1000, 0xFFFFFFF0u, 0x10u, true) == 1032, "playing, now wrapped past zero: 1000 + 32 ms");
    CHECK(ams_est_position(1000, 0xFFFFFFF0u, 0x10u, false) == 1000, "paused, now wrapped: 1000");

    // IPICO-191 ams_cmd_plan. START (PlayControl Previous): T steps back, plus one at P >= 3500 ms; diff is not used.
    plan_case("START T=0 P=0", AMS_RADIO_START, 0, 0, 0, 0, AMS_PLAN_NONE);
    plan_case("START T=0 P=3499", AMS_RADIO_START, 0, 0, 3499, 0, AMS_PLAN_NONE);
    plan_case("START T=0 P=3500", AMS_RADIO_START, 0, 0, 3500, 1, AMS_PLAN_PREV);
    plan_case("START T=0 P=9000", AMS_RADIO_START, 0, 0, 9000, 1, AMS_PLAN_PREV);
    plan_case("START T=1 P=1000", AMS_RADIO_START, 0, 1, 1000, 1, AMS_PLAN_PREV);
    plan_case("START T=1 P=4000", AMS_RADIO_START, 0, 1, 4000, 2, AMS_PLAN_PREV);
    plan_case("START T=2 P=1000", AMS_RADIO_START, 0, 2, 1000, 2, AMS_PLAN_PREV);
    plan_case("START T=2 P=4000", AMS_RADIO_START, 0, 2, 4000, 3, AMS_PLAN_PREV);
    // GOTO diff -1 (select R-1): k = 1 back step, plus one at P >= 3500 ms; T is the phone's own forward steps.
    plan_case("GOTO diff -1 T=0 P=3499", AMS_RADIO_GOTO, -1, 0, 3499, 1, AMS_PLAN_PREV);
    plan_case("GOTO diff -1 T=0 P=3500", AMS_RADIO_GOTO, -1, 0, 3500, 2, AMS_PLAN_PREV);
    plan_case("GOTO diff -1 T=1 P=1000", AMS_RADIO_GOTO, -1, 1, 1000, 2, AMS_PLAN_PREV);
    plan_case("GOTO diff -1 T=1 P=4000", AMS_RADIO_GOTO, -1, 1, 4000, 3, AMS_PLAN_PREV);
    // Owner's example: the radio knows 5 (R=5), selects 4 (diff -1), the phone went to 6 by itself (T=1): two Previous
    // below 3500 ms on track 6, three from 3500 ms.
    plan_case("owner example: R=5, select 4, phone on 6, P=1000", AMS_RADIO_GOTO, -1, 1, 1000, 2, AMS_PLAN_PREV);
    plan_case("owner example: R=5, select 4, phone on 6, P=3500", AMS_RADIO_GOTO, -1, 1, 3500, 3, AMS_PLAN_PREV);
    // GOTO diff +1 (select R+1, or PlayControl Next): m = diff - T Next steps; m <= 0 gives no Next.
    plan_case("GOTO diff +1 T=0", AMS_RADIO_GOTO, 1, 0, 0, 1, AMS_PLAN_NEXT);
    plan_case("GOTO diff +1 T=1 (phone already moved on)", AMS_RADIO_GOTO, 1, 1, 0, 0, AMS_PLAN_NONE);
    plan_case("GOTO diff +1 T=2 P=1000", AMS_RADIO_GOTO, 1, 2, 1000, 1, AMS_PLAN_PREV);
    plan_case("GOTO diff +1 T=2 P=4000", AMS_RADIO_GOTO, 1, 2, 4000, 2, AMS_PLAN_PREV);
    // GOTO diff 0 (select R): nothing to send, whatever T and P are.
    plan_case("GOTO diff 0 T=0", AMS_RADIO_GOTO, 0, 0, 0, 0, AMS_PLAN_NONE);
    plan_case("GOTO diff 0 T=1", AMS_RADIO_GOTO, 0, 1, 0, 0, AMS_PLAN_NONE);
    plan_case("GOTO diff 0 T=1 P=4000", AMS_RADIO_GOTO, 0, 1, 4000, 0, AMS_PLAN_NONE);
    // GOTO larger differences: Next steps for a plus, Previous steps (plus one from 3500 ms) for a minus.
    plan_case("GOTO diff +3 T=0", AMS_RADIO_GOTO, 3, 0, 0, 3, AMS_PLAN_NEXT);
    plan_case("GOTO diff -3 T=0 P=1000", AMS_RADIO_GOTO, -3, 0, 1000, 3, AMS_PLAN_PREV);
    plan_case("GOTO diff -3 T=0 P=4000", AMS_RADIO_GOTO, -3, 0, 4000, 4, AMS_PLAN_PREV);

    // IPICO-191 ams_ignore_back_select: a 'back' select (diff < 0) right after our 27 01 is ignored, once.
    CHECK(ams_ignore_back_select(-1, true, 10000, 10000, false), "back select at delta 0: ignored");
    CHECK(ams_ignore_back_select(-1, true, 10210, 10000, false), "back select at delta 210: ignored");
    CHECK(ams_ignore_back_select(-1, true, 10500, 10000, false), "back select at delta 500 (inclusive): ignored");
    CHECK(!ams_ignore_back_select(-1, true, 10501, 10000, false), "back select at delta 501: not ignored");
    CHECK(ams_ignore_back_select(-3, true, 10000, 10000, false), "back select diff -3 at delta 0: ignored");
    CHECK(!ams_ignore_back_select(-1, true, 10210, 10000, true), "already ignored for this 27 01: not ignored again");
    CHECK(!ams_ignore_back_select(-1, false, 10210, 10000, false), "no 27 01 yet: not ignored");
    CHECK(!ams_ignore_back_select(0, true, 10210, 10000, false), "diff 0 at delta 210: not ignored");
    CHECK(!ams_ignore_back_select(1, true, 10210, 10000, false), "diff +1 at delta 210: not ignored");
    // Wrap-safe: 27 01 at 0xFFFFFFF0 ms, the back select at 0x10 ms (delta 32): ignored.
    CHECK(ams_ignore_back_select(-1, true, 0x10u, 0xFFFFFFF0u, false), "wrap: back select 32 ms after 27 01 across the wrap: ignored");
    // The other way round: now 5 ms, 27 01 at 1000 ms, the delta is huge: not ignored.
    CHECK(!ams_ignore_back_select(-1, true, 5u, 1000u, false), "27 01 later than the select (huge unsigned delta): not ignored");

    if (!failures) printf("OK: all ams tests passed\n");
    return failures ? 1 : 0;
}
