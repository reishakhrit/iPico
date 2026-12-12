// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/ams.c firmware/probe/tests/test_ams.c -o /tmp/test_ams
#include <stdio.h>
#include <string.h>

#include "ams.h"

// IPICO-190 (not in ams.h yet): number of AMS "previous track" presses for a position in the current track.
int ams_prev_presses(uint32_t pos_ms, bool first_track);

// IPICO-190 (not in ams.h yet): true when new_title is a different track from old_title.
// Whitespace around the titles is ignored; an empty old title counts as a new track; an empty new title never does.
bool title_is_new_track(const char *old_title, const char *new_title);

// IPICO-190 (not in ams.h yet): true when a radio Toggle arrives right after the phone started the
// A2DP stream by itself (the phone resumed on its own; the Toggle would pause it). Window 2000 ms,
// wrap-safe unsigned subtraction.
bool toggle_is_echo(uint32_t now_ms, uint32_t last_stream_ms, bool has_stream);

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
    // IPICO-190: "previous" from the car. Above 3 s into the track, the first press restarts the track and the second
    // goes to the previous one; on the first track there is no previous track, so one press restarts it.
    CHECK(ams_prev_presses(0, true) == 1, "first track, start: one press");
    CHECK(ams_prev_presses(5000, true) == 1, "first track, 5 s in: one press (no previous track to go to)");
    CHECK(ams_prev_presses(0, false) == 1, "not first track, start: one press (go to the previous track)");
    CHECK(ams_prev_presses(3000, false) == 1, "exactly 3000 ms: one press (the rule is more than 3000 ms)");
    CHECK(ams_prev_presses(3001, false) == 2, "3001 ms, not first track: two presses (restart, then previous)");
    CHECK(ams_prev_presses(120000, false) == 2, "2 minutes in, not first track: two presses");
    // IPICO-190 review 2: the Previous queue (ams.h). A car Previous of 2 presses sends one now and queues the second; a press
    // while a Previous is pending queues all of its presses (no overwrite); the queue is cleared on disconnect;
    // only a completed Previous takes one from the queue.
    prev_follow_t pf;
    prev_follow_reset(&pf);
    CHECK(pf.follow == 0, "reset: no follow-up");
    CHECK(prev_follow_press(&pf, 2, false) && pf.follow == 1, "two presses, none pending: send one now, queue one (follow %d)", pf.follow);
    CHECK(prev_follow_press(&pf, 1, false) && pf.follow == 1, "one press, none pending: send now, nothing queued (follow %d)", pf.follow);
    prev_follow_reset(&pf);
    CHECK(!prev_follow_press(&pf, 2, true) && pf.follow == 2, "two presses while a Previous is pending: both queued, send none now (follow %d)", pf.follow);
    CHECK(prev_follow_on_complete(&pf, AMS_CMD_PREV) && pf.follow == 1, "completed Previous takes one from the queue (follow %d)", pf.follow);
    CHECK(!prev_follow_on_complete(&pf, AMS_CMD_PLAY) && pf.follow == 1, "another command completing does not touch the queue");
    CHECK(prev_follow_on_complete(&pf, AMS_CMD_PREV) && pf.follow == 0, "second completed Previous empties the queue");
    CHECK(!prev_follow_on_complete(&pf, AMS_CMD_PREV) && pf.follow == 0, "completed Previous with an empty queue: nothing to send");
    prev_follow_reset(&pf);
    prev_follow_press(&pf, 2, false);
    prev_follow_press(&pf, 2, true);
    prev_follow_press(&pf, 2, true);
    prev_follow_press(&pf, 2, true);
    prev_follow_press(&pf, 2, true);
    CHECK(pf.follow == 8, "the queue saturates at 8 (follow %d)", pf.follow);
    prev_follow_reset(&pf);
    CHECK(pf.follow == 0, "disconnect clears the queue");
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
    if (!failures) printf("OK: все тесты ams прошли\n");
    return failures ? 1 : 0;
}
