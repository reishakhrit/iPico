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

// IPICO-190 Previous count (not in ams.h yet): how many AMS Previous to send for a radio Previous, by the phone's real position.
// 0 = not a repeat (a new series: the caller sends one AMS Previous), 1 = repeat, the phone goes back by itself (send ONE),
// 2 = repeat, the phone restarts first (send TWO). series_open: a series is pending; track_changed: the track changed since;
// est_pos_ms: the phone's estimated position in the track now (ams_est_position).
int ams_press_count(bool series_open, bool track_changed, uint32_t est_pos_ms);
// IPICO-190 (not in ams.h yet): the phone's position now: elapsed + (now - info_time) while playing, elapsed alone when paused.
// Unsigned subtraction, wrap-safe. elapsed_ms and info_time_ms come from the last PlaybackInfo.
uint32_t ams_est_position(uint32_t elapsed_ms, uint32_t info_time_ms, uint32_t now_ms, bool playing);
// Repeated Next: true only if the series is open, no title has arrived since, and the delta is at most 10000 ms.
bool ams_next_repeat(bool series_open, bool title_arrived, uint32_t delta_ms);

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

int main(void) {
    char o[80];
    ams_to_ascii((const uint8_t *)"Тимур Шаов", strlen("Тимур Шаов"), o, sizeof(o));
    CHECK(!strcmp(o, "Timur Shaov"), "кириллица: %s", o);
    ams_to_ascii((const uint8_t *)"Großstadtmärchen – Ёж", strlen("Großstadtmärchen – Ёж"), o, sizeof(o));
    CHECK(!strcmp(o, "Grossstadtmaerchen - Ezh"), "латиница/тире/Ё: %s", o);
    ams_to_ascii((const uint8_t *)"Emoji \xF0\x9F\x8E\xB5!", 11, o, sizeof(o));
    CHECK(!strcmp(o, "Emoji _!"), "4-байтный: %s", o);
    ams_to_ascii((const uint8_t *)"bad \xD0", 5, o, sizeof(o));
    CHECK(!strcmp(o, "bad _"), "обрыв UTF-8: %s", o);
    char small[6];
    ams_to_ascii((const uint8_t *)"Щщщщ", strlen("Щщщщ"), small, sizeof(small));
    CHECK(strlen(small) == 5, "ограничение длины: %s", small);

    ams_to_ascii((const uint8_t *)"Chciałbym Łódź Żółć", strlen("Chciałbym Łódź Żółć"), o, sizeof(o));
    CHECK(!strcmp(o, "Chcialbym Lodz Zolc"), "польский: %s", o);
    ams_to_ascii((const uint8_t *)"Їжак Ґанок şeker ğ", strlen("Їжак Ґанок şeker ğ"), o, sizeof(o));
    CHECK(!strcmp(o, "Yizhak Ganok seker g"), "укр./тур.: %s", o);
    ams_to_ascii((const uint8_t *)"Σωκράτης", strlen("Σωκράτης"), o, sizeof(o));
    CHECK(!strcmp(o, "Sokratis"), "греческий: %s", o);
    ams_to_ascii((const uint8_t *)"שלום", strlen("שלום"), o, sizeof(o));
    CHECK(!strcmp(o, "shlvm"), "иврит: %s", o);
    // Georgian: mhedruli (lowercase per tr_georgian), mtavruli (uppercase per tr_georgian_up), composite letters
    ams_to_ascii((const uint8_t *)"ქართული", strlen("ქართული"), o, sizeof(o));
    CHECK(!strcmp(o, "kartuli"), "грузинский: %s", o);
    ams_to_ascii((const uint8_t *)"ᲥᲐᲠᲗᲣᲚᲘ", strlen("ᲥᲐᲠᲗᲣᲚᲘ"), o, sizeof(o));
    CHECK(!strcmp(o, "KARTULI"), "мтаврули: %s", o);
    ams_to_ascii((const uint8_t *)"Tbilisi - თბილისი_1", strlen("Tbilisi - თბილისი_1"), o, sizeof(o));
    CHECK(!strcmp(o, "Tbilisi - tbilisi_1"), "смесь с латиницей, дефисом, подчёркиванием: %s", o);
    ams_to_ascii((const uint8_t *)"ჟღშხძ", strlen("ჟღშხძ"), o, sizeof(o));
    CHECK(!strcmp(o, "zhghshkhdz"), "составные грузинские буквы (ჟ ღ შ ხ ძ): %s", o);
    // An unknown symbol (U+2603, 3 bytes) gives a "_" and does not break adjacent symbols.
    ams_to_ascii((const uint8_t *)"a\xE2\x98\x83" "b", 5, o, sizeof(o));
    CHECK(!strcmp(o, "a_b"), "неизвестный U+2603: %s", o);

    ams_update_t u;
    CHECK(upd("\x00\x01\x00", "1,1.000,123.456", &u) && u.state == 1 && u.ms == 123456, "PlaybackInfo: %d %lu",
          u.state, (unsigned long)u.ms);
    CHECK(upd("\x00\x01\x00", "0,0.0,", &u) && u.state == 0 && u.ms == 0, "пауза без позиции");
    CHECK(upd("\x02\x03\x00", "234.5", &u) && u.ms == 234500, "Duration");
    CHECK(upd("\x02\x02\x01", "Название", &u) && u.truncated && !strcmp(u.text, "Nazvanie"), "Title обрезан: %s",
          u.text);
    CHECK(upd("\x01\x00\x00", "17", &u) && u.number == 17, "Queue Index");
    uint8_t shortv[2] = {0, 1};
    CHECK(!ams_parse_update(shortv, 2, &u), "короткое уведомление");
    CHECK(!upd("\x09\x00\x00", "x", &u), "неизвестная сущность");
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
    // IPICO-190 Previous count by the phone's real position (pure function; bt.c calls it).
    CHECK(ams_press_count(false, false, 1000) == 0, "series closed: new series, one press (0)");
    CHECK(ams_press_count(true, true, 1000) == 0, "track changed since the first press: new series (0)");
    CHECK(ams_press_count(true, false, 0) == 1, "position 0: repeat, the phone goes back (1)");
    CHECK(ams_press_count(true, false, 1500) == 1, "position 1500 ms: repeat, the phone goes back (1)");
    CHECK(ams_press_count(true, false, 2699) == 1, "position 2699 ms: repeat, the phone goes back (1)");
    CHECK(ams_press_count(true, false, 2700) == 2, "position 2700 ms: repeat, the phone restarts first (2)");
    CHECK(ams_press_count(true, false, 3330) == 2, "position 3330 ms: repeat, the phone restarts first (2)");
    CHECK(ams_press_count(true, false, 5000) == 2, "position 5000 ms: repeat, the phone restarts first (2)");
    CHECK(ams_press_count(true, false, 60000) == 2, "position 60000 ms: repeat, the phone restarts first (2)");
    // IPICO-190 estimated position: elapsed from PlaybackInfo, plus the time since it while playing.
    CHECK(ams_est_position(1000, 100, 1100, true) == 2000, "playing: 1000 at t=100, now 1100 -> 2000");
    CHECK(ams_est_position(1000, 100, 1100, false) == 1000, "paused: 1000 at t=100, now 1100 -> 1000");
    CHECK(ams_est_position(1000, 100, 100, true) == 1000, "playing, no time since the info: 1000");
    CHECK(ams_est_position(1000, 0xFFFFFFF0u, 0x10u, true) == 1032, "playing, now wrapped past zero: 1000 + 32 ms");
    CHECK(ams_est_position(1000, 0xFFFFFFF0u, 0x10u, false) == 1000, "paused, now wrapped: 1000");
    // Repeated Next: the 10 s window of the series is unchanged.
    CHECK(ams_next_repeat(true, false, 9999), "Next 9999 ms, series open, no title: repeat");
    CHECK(ams_next_repeat(true, false, 10000), "Next 10000 ms: repeat");
    CHECK(!ams_next_repeat(true, false, 10001), "Next 10001 ms: not a repeat");
    CHECK(ams_press_count(true, false, 0) == 1, "same ms: repeat, send one (1)");
    // Repeated Next: the window closes when the title arrives.
    CHECK(ams_next_repeat(true, false, 9999), "Next 9999 ms, series open, no title: repeat");
    CHECK(ams_next_repeat(true, false, 10000), "Next 10000 ms: repeat");
    CHECK(!ams_next_repeat(true, false, 10001), "Next 10001 ms: not a repeat");
    CHECK(!ams_next_repeat(true, true, 1000), "Next with the title already arrived: not a repeat");
    CHECK(!ams_next_repeat(false, false, 1000), "Next with no open series: not a repeat");
    if (!failures) printf("OK: все тесты ams прошли\n");
    return failures ? 1 : 0;
}
