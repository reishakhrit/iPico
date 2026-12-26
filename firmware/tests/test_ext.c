// Tests of ext/ (iPod emulation for MINI) on top of iap/, serial transport:
// cc -std=c11 -Wall -Wextra -I firmware -I firmware/iap firmware/iap/*.c -I firmware/ext firmware/ext/*.c firmware/car_order.c firmware/ams.c
//    firmware/tests/test_ext.c -o /tmp/test_ext && /tmp/test_ext
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "car_order.h"
#include "ext.h"

static int failures;
#define CHECK(c, ...)                                                       \
    do {                                                                    \
        if (!(c)) {                                                         \
            failures++;                                                     \
            printf("FAIL %d: ", __LINE__);                                  \
            printf(__VA_ARGS__);                                            \
            printf("\n");                                                   \
        }                                                                   \
    } while (0)

static uint8_t out[64][96];
static uint16_t outn[64];
static int nout;
static char last_ctrl[16];
static uint32_t last_arg;
static uint32_t last_held;  // Deferred request mask (action "held" from ext/ release_held)

static void cap(const uint8_t *d, uint16_t n) {
    if (nout < 64) {
        memcpy(out[nout], d, n);
        outn[nout] = n;
    }
    nout++;
}
static void nolog(const char *f, ...) { (void)f; }
// The car order module joined to ext/ the way bt/ does it (bt_on_ctrl, order_apply); off unless a test turns it on.
static car_order_t order;
static bool joined;
static iap_ctx_t *joined_ctx;

static void order_apply(const co_out_t *o) {
    if (o->send_27_01) ext_set_track(joined_ctx, o->number, 0);
    if (o->ack_arrival) ext_track_settled_last(joined_ctx);
    for (uint8_t i = 0; i < o->settled; i++) ext_track_settled(joined_ctx);
    ext_player.index = co_current(&order);
}

static void on_ctrl(const char *a, uint32_t arg) {
    if (joined && (!strcmp(a, "next") || !strcmp(a, "track"))) {
        co_out_t o = co_radio(&order, !strcmp(a, "next") ? CO_RADIO_NEXT : CO_RADIO_SELECT, arg, 0, 1000);
        order_apply(&o);
    }
    if (!strcmp(a, "held")) {  // Delayed requests: do not overwrite last_ctrl (head unit action)
        last_held = arg;
        return;
    }
    snprintf(last_ctrl, sizeof(last_ctrl), "%s", a);
    last_arg = arg;
}

// Send the payload as a packet FF 55 LEN … CHK from the head unit.
static void car(iap_ctx_t *c, const uint8_t *p, size_t n) {
    uint8_t b[96];
    b[0] = 0xFF;
    b[1] = 0x55;
    b[2] = (uint8_t)n;
    memcpy(b + 3, p, n);
    uint8_t s = (uint8_t)n;
    for (size_t i = 0; i < n; i++) s = (uint8_t)(s + p[i]);
    b[3 + n] = (uint8_t)(0x100 - s);
    nout = 0;
    iap_on_serial(c, b, (uint16_t)(n + 4));
}

// Payload of the k-th probe reply (without FF 55 LEN and checksum).
static const uint8_t *pay(int k) { return out[k] + 3; }

// Final ACKs 00 for the command cmd (group 0x04) among all packets since nout was last cleared.
static int count_final(uint8_t cmd) {
    int n = 0;
    for (int k = 0; k < nout && k < 64; k++)
        if (pay(k)[0] == 0x04 && pay(k)[2] == 0x01 && pay(k)[3] == 0x00 && pay(k)[5] == cmd) n++;
    return n;
}

// The phone acknowledges the AMS command in flight, then sends the title of the new track.
static void phone_ack(void) {
    co_out_t o = co_att_ack(&order, true, 0, 1100);
    order_apply(&o);
}
static void phone_title(void) {
    co_out_t o = co_title(&order, 0, 1200);
    order_apply(&o);
}

// IPICO-190 (not in ext.h yet): the phone's AMS answer was accepted and the elapsed time restarted; this finishes a
// pending PlayControl (Next/Previous) with the final ACK 00 at once. A second call sends nothing.
void ext_track_settled(iap_ctx_t *ctx);

// Final ACKs 00 for PlayControl 0x29 among the packets sent from index 'from' on:
// 04 00 01 00 00 29 (status 00, command id 00 29).
static int count_ack00(int from) {
    int n = 0;
    for (int k = from; k < nout; k++)
        if (pay(k)[0] == 0x04 && pay(k)[1] == 0x00 && pay(k)[2] == 0x01 && pay(k)[3] == 0x00 && pay(k)[4] == 0x00 &&
            pay(k)[5] == 0x29)
            n++;
    return n;
}

int main(void) {
    static iap_ctx_t c;
    iap_init(&c, true, cap, nolog);
    c.serial = true;
    c.ext = ext_handle;
    ext_init(on_ctrl);
    CHECK(!strcmp(ext_seek_reply_name(), "stop"), "default seekreply mode is stop, got %s", ext_seek_reply_name());

    const uint8_t idl[] = {0x00, 0x13, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0};
    car(&c, idl, sizeof(idl));
    CHECK(nout == 2, "on 0x13 — ACK and GetAccessoryInfo, n=%d", nout);
    CHECK(pay(0)[1] == 0x02 && pay(0)[2] == 0x00 && pay(0)[3] == 0x13, "ACK 00 13");
    CHECK(pay(1)[1] == 0x27 && pay(1)[2] == 0x00, "GetAccessoryInfo 00");
    // chain 00→01→04→05→06→07→end
    const uint8_t chain[][2] = {{0x00, 0x01}, {0x01, 0x04}, {0x04, 0x05}, {0x05, 0x06}, {0x06, 0x07}};
    for (int i = 0; i < 5; i++) {
        const uint8_t r[] = {0x00, 0x28, chain[i][0], 0, 0};
        car(&c, r, sizeof(r));
        CHECK(nout == 1 && pay(0)[1] == 0x27 && pay(0)[2] == chain[i][1], "chain %d", i);
    }
    const uint8_t r7[] = {0x00, 0x28, 0x07, 0};
    car(&c, r7, sizeof(r7));
    CHECK(nout == 0, "after type 07 — silence");

    // 0x04 before EnterExtendedInterfaceMode → ACK bad param
    const uint8_t gps[] = {0x04, 0x00, 0x1C};
    car(&c, gps, sizeof(gps));
    CHECK(nout == 1 && pay(0)[0] == 0x04 && pay(0)[2] == 0x01 && pay(0)[3] == 0x04, "0x04 before mode — ACK 04");
    const uint8_t req[] = {0x00, 0x03};
    car(&c, req, sizeof(req));
    CHECK(nout == 1 && pay(0)[1] == 0x04 && pay(0)[2] == 0x00, "RequestRemoteUIMode → 00");
    const uint8_t enter[] = {0x00, 0x05};
    car(&c, enter, sizeof(enter));
    CHECK(nout == 1 && pay(0)[1] == 0x02 && pay(0)[3] == 0x05 && ext_player.ext_mode, "Enter → ACK, mode");
    car(&c, req, sizeof(req));
    CHECK(pay(0)[2] == 0x01, "RequestRemoteUIMode → 01 after entering");

    // model
    const uint8_t model[] = {0x00, 0x0D};
    car(&c, model, sizeof(model));
    CHECK(nout == 1 && !memcmp(pay(0) + 2, "\x00\x0B\x00\x05PA146FD", 11), "PA146FD model");

    // GetPlayStatus
    ext_set_len(200000);
    car(&c, gps, sizeof(gps));
    CHECK(nout == 1 && pay(0)[2] == 0x1D && pay(0)[3] == 0x00 && pay(0)[4] == 0x03 && pay(0)[5] == 0x0D &&
              pay(0)[6] == 0x40 && pay(0)[11] == 0,
          "0x1D: duration 200000, stop");
    // notifications and track
    const uint8_t notif[] = {0x04, 0x00, 0x26, 0x01};
    car(&c, notif, sizeof(notif));
    CHECK(ext_player.notify && pay(0)[2] == 0x01 && pay(0)[3] == 0x00 && pay(0)[5] == 0x26, "0x26 → ACK");
    ext_set_text('t', "Song");
    nout = 0;
    ext_set_track(&c, 5, 10);
    CHECK(nout == 1 && pay(0)[2] == 0x27 && pay(0)[3] == 0x01 && pay(0)[7] == 5, "27 01 index 5");
    const uint8_t title[] = {0x04, 0x00, 0x20, 0, 0, 0, 5};
    car(&c, title, sizeof(title));
    CHECK(nout == 1 && pay(0)[2] == 0x21 && !strcmp((const char *)pay(0) + 3, "Song"), "current name");
    const uint8_t title2[] = {0x04, 0x00, 0x20, 0, 0, 0, 7};
    car(&c, title2, sizeof(title2));
    CHECK(!strcmp((const char *)pay(0) + 3, "Song"), "for any number — current name: %s", (const char *)pay(0) + 3);
    // database records: 3 records of category 05
    const uint8_t db[] = {0x04, 0x00, 0x1A, 0x05, 0, 0, 0, 4, 0, 0, 0, 3};
    car(&c, db, sizeof(db));
    CHECK(nout == 3 && pay(0)[2] == 0x1B && pay(0)[6] == 4 && !strcmp((const char *)pay(1) + 7, "Song"),
          "0x1B: 3 records, second is the current track");
    // PlayControl next → ACK + CTRL next (IPICO-191: the board counts the Next itself; the index is not changed here)
    const uint8_t next[] = {0x04, 0x00, 0x29, 0x03};
    car(&c, next, sizeof(next));
    ext_set_track(&c, ext_player.index, 0);  // finish “in progress”
    CHECK(pay(0)[2] == 0x01 && !strcmp(last_ctrl, "next") && last_arg == 0 && ext_player.index == 5 &&
              ext_player.state == 1,
          "next → ctrl next 0, index unchanged at 5, playing: %s %lu index %lu", last_ctrl, (unsigned long)last_arg,
          (unsigned long)ext_player.index);
    // the Next's own final ACK 00 (0x29) is owed until the phone answers: settled here and checked (IPICO-191)
    nout = 0;
    ext_track_settled(&c);
    CHECK(nout == 1 && pay(0)[2] == 0x01 && pay(0)[3] == 0x00 && pay(0)[5] == 0x29,
          "Next: final ACK 00 for 0x29 when settled (packets %d)", nout);
    const uint8_t sel[] = {0x04, 0x00, 0x37, 0, 0, 0, 9};
    car(&c, sel, sizeof(sel));
    CHECK(ext_player.index == 9 && ext_player.state == 1 && nout == 1 && pay(0)[2] == 0x01 && pay(0)[3] == 0x06 &&
              pay(0)[4] == 0x37 && !strcmp(last_ctrl, "track") && last_arg == 9,
          "0x37 → index 9, ctrl track 9, ACK “in progress” (ctrl %s %lu)", last_ctrl, (unsigned long)last_arg);
    nout = 0;
    ext_set_text('t', "New");
    ext_set_track(&c, 9, 0);  // new name
    CHECK(nout == 1 && pay(0)[2] == 0x27 && pay(0)[3] == 0x01 && pay(0)[7] == 9,
          "name received → 27 01 once, no ACK 00 yet (packets %d)", nout);
    nout = 0;
    ext_track_settled(&c);  // the phone accepted the Next/Previous: the final ACK 00 goes out now
    CHECK(nout == 1 && pay(0)[2] == 0x01 && pay(0)[3] == 0x00 && pay(0)[5] == 0x37,
          "phone accepted → final ACK 00 on 0x37 (packets %d)", nout);
    // IPICO-190 late title: name, artist and album requests during “in progress” are answered at once with the data we
    // have (no hold); the title arrives as 27 01 once; the final ACK 00 is sent only by ext_track_settled(); no timeout.
    const uint8_t title_req[] = {0x04, 0x00, 0x20, 0, 0, 0, 3};
    const uint8_t artist_req[] = {0x04, 0x00, 0x22, 0, 0, 0, 3};
    const uint8_t album_req[] = {0x04, 0x00, 0x24, 0, 0, 0, 3};
    ext_tick(&c, 20000000);
    const uint8_t sel2[] = {0x04, 0x00, 0x37, 0, 0, 0, 3};
    car(&c, sel2, sizeof(sel2));
    ext_set_state(&c, 2);
    CHECK(nout == 1 && pay(0)[3] == 0x06 && pay(0)[4] == 0x37, "0x37 → “in progress” (packets %d)", nout);
    car(&c, title_req, sizeof(title_req));
    CHECK(nout == 1 && pay(0)[2] == 0x21, "name during “in progress” — answered at once (packets %d)", nout);
    car(&c, artist_req, sizeof(artist_req));
    CHECK(nout == 1 && pay(0)[2] == 0x23, "performer during “in progress” — answered at once (packets %d)", nout);
    car(&c, album_req, sizeof(album_req));
    CHECK(nout == 1 && pay(0)[2] == 0x25, "album during “in progress” — answered at once (packets %d)", nout);
    ext_set_text('t', "Next Song");
    ext_set_text('a', "Artist2");
    ext_set_text('l', "Album2");
    nout = 0;
    ext_set_track(&c, 3, 0);
    CHECK(nout == 1 && pay(0)[2] == 0x27 && pay(0)[3] == 0x01 && pay(0)[7] == 3,
          "title arrives: 27 01 index 3 once, no ACK 00 (packets %d)", nout);
    ext_tick(&c, 44000000);  // 24 s later: no timeout any more
    CHECK(nout == 1, "no final ACK by timeout (packets %d)", nout);
    ext_track_settled(&c);
    CHECK(nout == 2 && pay(1)[2] == 0x01 && pay(1)[3] == 0x00 && pay(1)[5] == 0x37,
          "phone accepted → final ACK 00 on 0x37 (packets %d)", nout);

    // without an active change, the request is answered at once; automatic track change (ext_set_track without a request) is also at once
    car(&c, title_req, sizeof(title_req));
    CHECK(nout == 1 && pay(0)[2] == 0x21 && !strcmp((const char *)pay(0) + 3, "Next Song"), "no change — reply at once (packets %d)", nout);
    nout = 0;
    ext_set_track(&c, 4, 0);
    CHECK(nout == 1 && pay(0)[2] == 0x27 && pay(0)[3] == 0x01 && pay(0)[7] == 4, "auto track change — 27 01 at once (packets %d)", nout);

    const uint8_t play[] = {0x04, 0x00, 0x29, 0x0A};
    car(&c, play, sizeof(play));
    CHECK(ext_player.state == 1 && !strcmp(last_ctrl, "play"), "play");
    // Position once per second while playing (clock beyond track-change ticks)
    nout = 0;
    ext_tick(&c, 50000000);
    ext_set_pos(0);
    nout = 0;
    ext_tick(&c, 51000000);
    ext_tick(&c, 51500000);  // less than a second — no notification
    CHECK(nout == 1 && pay(0)[2] == 0x27 && pay(0)[3] == 0x04 && ext_player.pos_ms == 1000, "27 04 position once per second, pos=%lu", (unsigned long)ext_player.pos_ms);
    CHECK(ext_set_seek_reply("pos"), "pos set for the position tests below");
    // IPICO-190: PlayControl codes 05/06/07 (the radio's fast forward and rewind): ACK 00, then at once 27 04 (the
    // position) while playing with notifications on. Expected: 2 packets; notifications off: the ACK only.
    ext_player.notify = true;
    ext_player.state = 1;
    const uint8_t seek_code[3][4] = {{0x04, 0x00, 0x29, 0x05}, {0x04, 0x00, 0x29, 0x06}, {0x04, 0x00, 0x29, 0x07}};
    for (int k = 0; k < 3; k++) {
        car(&c, seek_code[k], sizeof(seek_code[k]));
        CHECK(nout == 2 && pay(0)[2] == 0x01 && pay(0)[3] == 0x00 && pay(0)[5] == 0x29 && pay(1)[2] == 0x27 &&
                  pay(1)[3] == 0x04,
              "PlayControl %02X: ACK 00, then 27 04 at once (packets %d)", seek_code[k][3], nout);
    }
    ext_player.notify = false;
    car(&c, seek_code[2], sizeof(seek_code[2]));
    CHECK(nout == 1 && pay(0)[2] == 0x01 && pay(0)[3] == 0x00, "PlayControl 07 with notifications off: ACK only");
    // IPICO-190 (77cd83d): the position is sent whatever the play state. With state 0 and notifications on the
    // existing stopped-state rule adds 27 00 after it: ACK 00, 27 04, 27 00 (3 packets).
    ext_player.notify = true;
    ext_player.state = 0;
    for (int k = 0; k < 3; k++) {
        car(&c, seek_code[k], sizeof(seek_code[k]));
        CHECK(nout == 3 && pay(0)[2] == 0x01 && pay(0)[3] == 0x00 && pay(0)[5] == 0x29 && pay(1)[2] == 0x27 &&
                  pay(1)[3] == 0x04 && pay(2)[2] == 0x27 && pay(2)[3] == 0x00,
              "state 0, PlayControl %02X: ACK 00, 27 04, 27 00 (packets %d)", seek_code[k][3], nout);
    }
    ext_player.notify = false;
    car(&c, seek_code[1], sizeof(seek_code[1]));
    CHECK(nout == 1 && pay(0)[2] == 0x01 && pay(0)[3] == 0x00, "state 0, PlayControl 06 with notifications off: ACK only");
    ext_player.state = 1;
    ext_player.notify = true;
    // IPICO-190 (c9b74bd): seekreply modes pos, stop, both. Notifications on, play state 1 (no trailing 27 00).
    ext_player.state = 1;
    ext_player.notify = true;
    const uint8_t ff[] = {0x04, 0x00, 0x29, 0x05}, rew[] = {0x04, 0x00, 0x29, 0x06}, end[] = {0x04, 0x00, 0x29, 0x07};
    CHECK(ext_set_seek_reply("stop") && !strcmp(ext_seek_reply_name(), "stop"), "mode stop");
    car(&c, ff, sizeof(ff));
    CHECK(nout == 1 && pay(0)[2] == 0x01, "stop: 05 → ACK only; the stop code is sent at 07 (packets %d)", nout);
    car(&c, rew, sizeof(rew));
    CHECK(nout == 1 && pay(0)[2] == 0x01, "stop: 06 → ACK only (packets %d)", nout);
    car(&c, end, sizeof(end));  // the last direction was REW: the stop code 03 again
    CHECK(nout == 2 && pay(1)[2] == 0x27 && pay(1)[3] == 0x03, "stop: 07 → 27 03, the last direction (packets %d)", nout);
    CHECK(ext_set_seek_reply("pos") && !strcmp(ext_seek_reply_name(), "pos"), "mode pos");
    car(&c, ff, sizeof(ff));
    CHECK(nout == 2 && pay(1)[2] == 0x27 && pay(1)[3] == 0x04, "pos: 05 → 27 04 only (packets %d)", nout);
    CHECK(ext_set_seek_reply("both") && !strcmp(ext_seek_reply_name(), "both"), "mode both");
    car(&c, ff, sizeof(ff));
    CHECK(nout == 2 && pay(0)[2] == 0x01 && pay(1)[2] == 0x27 && pay(1)[3] == 0x04,
          "both: 05 → ACK, then 27 04 (packets %d)", nout);
    car(&c, rew, sizeof(rew));
    CHECK(nout == 2 && pay(0)[2] == 0x01 && pay(1)[2] == 0x27 && pay(1)[3] == 0x04,
          "both: 06 → ACK, then 27 04 (packets %d)", nout);
    CHECK(!ext_set_seek_reply("sometimes") && !strcmp(ext_seek_reply_name(), "both"), "unknown mode is refused, mode kept");
    CHECK(ext_set_seek_reply("pos"), "default restored");
    // IPICO-190 review 2 (tests first): the stop code is sent only on 07 in stop and both; 05 and 06 give the ACK
    // only in stop; in pos and both 05 and 06 give the ACK and 27 04; seek_dir resets after 07 and in ext_init.
    const uint8_t ff2[] = {0x04, 0x00, 0x29, 0x05}, rew2[] = {0x04, 0x00, 0x29, 0x06}, end2[] = {0x04, 0x00, 0x29, 0x07};
    ext_init(on_ctrl);
    ext_player.ext_mode = true;
    ext_player.notify = true;
    ext_player.state = 1;
    CHECK(ext_set_seek_reply("stop"), "review2: mode stop");
    car(&c, ff2, sizeof(ff2));
    CHECK(nout == 1 && pay(0)[2] == 0x01 && pay(0)[3] == 0x00, "stop: 05 → ACK only, no stop code yet (packets %d)", nout);
    car(&c, end2, sizeof(end2));
    CHECK(nout == 2 && pay(0)[2] == 0x01 && pay(1)[2] == 0x27 && pay(1)[3] == 0x02,
          "stop: 07 after FF → 27 02 at 07 (packets %d)", nout);
    car(&c, end2, sizeof(end2));
    CHECK(nout == 1 && pay(0)[2] == 0x01, "stop: second 07 has no stop code (the direction was used) (packets %d)", nout);
    ext_init(on_ctrl);
    ext_player.ext_mode = true; ext_player.notify = true; ext_player.state = 1;
    CHECK(ext_set_seek_reply("stop"), "review2: mode stop after init");
    car(&c, rew2, sizeof(rew2));
    CHECK(nout == 1 && pay(0)[2] == 0x01, "stop: 06 → ACK only (packets %d)", nout);
    car(&c, end2, sizeof(end2));
    CHECK(nout == 2 && pay(1)[2] == 0x27 && pay(1)[3] == 0x03, "stop: 07 after REW → 27 03 (packets %d)", nout);
    ext_init(on_ctrl);
    ext_player.ext_mode = true; ext_player.notify = true; ext_player.state = 1;
    CHECK(ext_set_seek_reply("stop"), "review2: mode stop after init again");
    car(&c, end2, sizeof(end2));
    CHECK(nout == 1 && pay(0)[2] == 0x01, "after ext_init: 07 with no direction has no stop code (packets %d)", nout);
    CHECK(ext_set_seek_reply("both"), "review2: mode both");
    car(&c, ff2, sizeof(ff2));
    CHECK(nout == 2 && pay(0)[2] == 0x01 && pay(1)[2] == 0x27 && pay(1)[3] == 0x04,
          "both: 05 → ACK then 27 04 (packets %d)", nout);
    car(&c, end2, sizeof(end2));
    CHECK(nout == 3 && pay(1)[2] == 0x27 && pay(1)[3] == 0x02 && pay(2)[2] == 0x27 && pay(2)[3] == 0x04,
          "both: 07 after FF → ACK, 27 02, 27 04 (packets %d)", nout);
    ext_init(on_ctrl);
    ext_player.ext_mode = true; ext_player.notify = true; ext_player.state = 1;
    CHECK(ext_set_seek_reply("both"), "review2: mode both after init");
    car(&c, end2, sizeof(end2));
    CHECK(nout == 2 && pay(1)[2] == 0x27 && pay(1)[3] == 0x04, "both: 07 with no direction → 27 04 only (packets %d)", nout);
    CHECK(ext_set_seek_reply("pos"), "review2: mode pos");
    car(&c, ff2, sizeof(ff2));
    CHECK(nout == 2 && pay(0)[2] == 0x01 && pay(1)[2] == 0x27 && pay(1)[3] == 0x04, "pos: 05 → ACK then 27 04 (packets %d)", nout);
    car(&c, end2, sizeof(end2));
    CHECK(nout == 2 && pay(1)[2] == 0x27 && pay(1)[3] == 0x04, "pos: 07 → 27 04 only, no stop code (packets %d)", nout);
    ext_init(on_ctrl);
    ext_player.ext_mode = true; ext_player.notify = true; ext_player.state = 1;
    CHECK(ext_set_seek_reply("pos"), "review2: default restored");
    // stop → 27 00
    const uint8_t stop[] = {0x04, 0x00, 0x29, 0x02};
    car(&c, stop, sizeof(stop));
    CHECK(nout == 2 && pay(1)[2] == 0x27 && pay(1)[3] == 0x00, "stop → 27 00");
    // unknown command of group 04 → ACK 02
    const uint8_t unk[] = {0x04, 0x00, 0x7E};
    car(&c, unk, sizeof(unk));
    CHECK(nout == 1 && pay(0)[3] == 0x02 && pay(0)[5] == 0x7E, "unknown → ACK 02");

    // IPICO-190 final ACK (tests first): a radio PlayControl 04 waits for the phone ("in progress", ACK 06). The final
    // ACK 00 is sent by ext_track_settled() at once, not before it is called, and only once.
    // Pending ACK: 04 00 01 06 29 ... (status 06, 1-byte command echo); final ACK: 04 00 01 00 00 29 (status 00).
    // car() resets nout, so the replies to this frame are pay(0) .. pay(nout-1).
    {
        const uint8_t pc4[] = {0x04, 0x00, 0x29, 0x04};  // PlayControl: previous
        int base = 0;
        // owed final ACKs left by the earlier cases: each settle answers one, so the count is checked (must be 0 here)
        int owed = 0;
        for (;;) {
            nout = 0;
            ext_track_settled(&c);
            if (!nout || owed > 8) break;
            owed++;
        }
        CHECK(owed == 0, "owed final ACKs before the 04 request: %d", owed);
        ext_tick(&c, 60000000);  // sets the clock the pending deadline is counted from (request time + 3 s)
        car(&c, pc4, sizeof(pc4));
        CHECK(nout == base + 1 && pay(base)[2] == 0x01 && pay(base)[3] == 0x06 && pay(base)[4] == 0x29,
              "PlayControl 04 → pending ACK 06 at once (packets %d)", nout - base);
        ext_tick(&c, 61000000);  // 1 s after the request: still pending
        CHECK(count_ack00(base) == 0, "no final ACK before ext_track_settled (packets %d)", nout - base);
        ext_track_settled(&c);
        CHECK(count_ack00(base) == 1, "ext_track_settled → final ACK 00 for 29 at once (ACKs %d)", count_ack00(base));
        int after = nout;
        ext_track_settled(&c);
        CHECK(nout == after && count_ack00(base) == 1, "second ext_track_settled sends nothing (packets %d)", nout - after);
    }
    // IPICO-191: PlayControl Previous (04 and 09) is a restart request: the index does not change, the board gets
    // ctrl("restart", 0) instead of a track number. The board decides between restart and back-one-track (ams_cmd_plan).
    {
        ext_set_track(&c, 0, 10);
        nout = 0;
        last_ctrl[0] = 0;
        last_arg = 99;
        const uint8_t prev4[] = {0x04, 0x00, 0x29, 0x04};
        car(&c, prev4, sizeof(prev4));
        CHECK(ext_player.index == 0 && !strcmp(last_ctrl, "restart") && last_arg == 0,
              "Previous 04 at track 0: index stays 0, restart request (index %lu, ctrl %s %lu)",
              (unsigned long)ext_player.index, last_ctrl, (unsigned long)last_arg);
        ext_track_settled(&c);
    }
    {
        ext_set_track(&c, 4, 10);
        nout = 0;
        last_ctrl[0] = 0;
        last_arg = 99;
        const uint8_t prev9[] = {0x04, 0x00, 0x29, 0x09};
        car(&c, prev9, sizeof(prev9));
        CHECK(ext_player.index == 4 && !strcmp(last_ctrl, "restart") && last_arg == 0,
              "Previous 09 at track 4: index stays 4, restart request (index %lu, ctrl %s %lu)",
              (unsigned long)ext_player.index, last_ctrl, (unsigned long)last_arg);
        ext_track_settled(&c);
    }
    {
        // IPICO-191: PlayControl Next (08) is a 'next' request, the index is not changed (the board counts it).
        ext_set_track(&c, 9, 10);
        nout = 0;
        last_ctrl[0] = 0;
        last_arg = 99;
        const uint8_t next8[] = {0x04, 0x00, 0x29, 0x08};
        car(&c, next8, sizeof(next8));
        CHECK(ext_player.index == 9 && !strcmp(last_ctrl, "next") && last_arg == 0,
              "Next 08 at track 9 of 10: index stays 9, ctrl next 0 (index %lu, ctrl %s %lu)",
              (unsigned long)ext_player.index, last_ctrl, (unsigned long)last_arg);
        ext_track_settled(&c);
    }
    // IPICO-191 round 3: the owed final ACKs are a FIFO. First settle all owed ones (counted), then owe a 0x29 (oldest) and a
    // 0x37 (newest). ext_track_settled_last answers the newest (37); ext_track_settled answers the oldest (29).
    {
        int owed = 0;
        for (;;) {
            nout = 0;
            ext_track_settled(&c);
            if (!nout || owed > 8) break;
            owed++;
        }
        nout = 0;
        ext_track_settled_last(&c);
        CHECK(nout == 0, "nothing owed: ext_track_settled_last sends nothing (packets %d)", nout);
        const uint8_t n29[] = {0x04, 0x00, 0x29, 0x03};  // Next: owes the final ACK 00 for 29 (the oldest)
        car(&c, n29, sizeof(n29));
        const uint8_t s37[] = {0x04, 0x00, 0x37, 0, 0, 0, 2};  // select 2: owes the final ACK 00 for 37 (the newest)
        car(&c, s37, sizeof(s37));
        nout = 0;
        ext_track_settled_last(&c);
        CHECK(nout == 1 && pay(0)[2] == 0x01 && pay(0)[3] == 0x00 && pay(0)[5] == 0x37,
              "newest first: ext_track_settled_last answers 37 with final ACK 00 (packets %d, id %02X)", nout, pay(0)[5]);
        nout = 0;
        ext_track_settled(&c);
        CHECK(nout == 1 && pay(0)[2] == 0x01 && pay(0)[3] == 0x00 && pay(0)[5] == 0x29,
              "oldest: ext_track_settled answers 29 with final ACK 00 (packets %d, id %02X)", nout, pay(0)[5]);
        nout = 0;
        ext_track_settled(&c);
        CHECK(nout == 0, "after both: nothing owed (packets %d)", nout);
    }
    // IPICO-206: a select outside the list (0..total-1) leaves index, position and state; the command still goes to the
    // order module (ctrl "track"), which answers it with the final ACK 00.
    {
        const uint32_t outside[] = {10, 0xFFFFFFFFu};
        const uint8_t cmds[] = {0x37, 0x28};
        CHECK(ext_player.total == 10, "total %lu (want 10)", (unsigned long)ext_player.total);
        for (int i = 0; i < 2; i++) {
            for (int j = 0; j < 2; j++) {
                const uint32_t n = outside[j];
                const uint8_t sel_out[] = {0x04, 0x00, cmds[i], (uint8_t)(n >> 24), (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n};
                ext_player.index = 4;
                ext_player.pos_ms = 1234;
                ext_player.state = 2;
                last_ctrl[0] = 0;
                car(&c, sel_out, sizeof(sel_out));
                CHECK(ext_player.index == 4 && ext_player.pos_ms == 1234 && ext_player.state == 2,
                      "%02X %lu outside the list: index %lu, pos %lu, state %u (want 4 1234 2)", cmds[i], (unsigned long)n,
                      (unsigned long)ext_player.index, (unsigned long)ext_player.pos_ms, ext_player.state);
                CHECK(nout == 1 && pay(0)[3] == 0x06 && pay(0)[4] == cmds[i] && !strcmp(last_ctrl, "track") && last_arg == n,
                      "%02X %lu: ACK 06 and ctrl track (packets %d, ctrl %s %lu)", cmds[i], (unsigned long)n, nout,
                      last_ctrl, (unsigned long)last_arg);
                nout = 0;
                ext_track_settled_last(&c);
                CHECK(nout == 1 && pay(0)[3] == 0x00 && pay(0)[5] == cmds[i], "%02X: its final ACK 00 (packets %d)", cmds[i], nout);
            }
        }
        const uint8_t sel_last[] = {0x04, 0x00, 0x37, 0, 0, 0, 9};  // the last number of the list is accepted
        car(&c, sel_last, sizeof(sel_last));
        CHECK(ext_player.index == 9 && ext_player.pos_ms == 0 && ext_player.state == 1, "select 9: index %lu, state %u",
              (unsigned long)ext_player.index, ext_player.state);
        ext_track_settled_last(&c);
    }
    // exit from mode
    const uint8_t exitm[] = {0x00, 0x06};
    car(&c, exitm, sizeof(exitm));
    CHECK(!ext_player.ext_mode && !ext_player.notify, "Exit");

    // IPICO-210: leaving Extended mode drops the owed final ACKs; nothing of them is sent later, also after re-entering.
    {
        car(&c, enter, sizeof(enter));
        const uint8_t next[] = {0x04, 0x00, 0x29, 0x08};
        const uint8_t select[] = {0x04, 0x00, 0x37, 0, 0, 0, 2};
        car(&c, next, sizeof(next));
        car(&c, select, sizeof(select));  // two final ACKs are owed now
        car(&c, exitm, sizeof(exitm));
        CHECK(nout == 1 && pay(0)[1] == 0x02 && pay(0)[3] == 0x06, "Exit with owed ACKs: only its own ACK (packets %d)", nout);
        nout = 0;
        ext_track_settled(&c);
        ext_track_settled_last(&c);
        CHECK(nout == 0, "after Exit nothing is owed (packets %d)", nout);
        car(&c, enter, sizeof(enter));
        nout = 0;
        ext_track_settled(&c);
        ext_track_settled_last(&c);
        CHECK(nout == 0, "after re-entering nothing is owed (packets %d)", nout);
        // a new command gets its own final ACK, not one left from before
        car(&c, select, sizeof(select));
        nout = 0;
        ext_track_settled(&c);
        CHECK(nout == 1 && pay(0)[2] == 0x01 && pay(0)[3] == 0x00 && pay(0)[5] == 0x37,
              "new select: final ACK 00 for 37 (packets %d, id %02X)", nout, pay(0)[5]);
        nout = 0;
        ext_track_settled(&c);
        CHECK(nout == 0, "and only one (packets %d)", nout);
        car(&c, exitm, sizeof(exitm));
    }

    // IPICO-210 (review of PR #58): the order of a command sent before Exit goes on. Its completion must answer nothing,
    // and above all must not answer a command given after re-entering before that command is done.
    {
        const uint8_t next[] = {0x04, 0x00, 0x29, 0x08};
        const uint8_t select3[] = {0x04, 0x00, 0x37, 0, 0, 0, 3};
        const uint8_t outside[] = {0x04, 0x00, 0x37, 0, 0, 0, 50};
        joined = true;
        joined_ctx = &c;
        co_init(&order, 10);
        co_reset(&order, 4);

        // Next (A), Exit, Enter, select 3 (B), then A completes, then B.
        car(&c, enter, sizeof(enter));
        car(&c, next, sizeof(next));
        phone_ack();  // A waits for the title
        car(&c, exitm, sizeof(exitm));
        car(&c, enter, sizeof(enter));
        car(&c, select3, sizeof(select3));  // B is queued behind A
        CHECK(count_final(0x37) == 0 && co_queue_len(&order) == 1, "B queued: final ACK %d, queue %u", count_final(0x37),
              co_queue_len(&order));
        nout = 0;
        phone_title();  // A is done, B starts
        CHECK(count_final(0x29) == 0, "A completes after Exit: no ACK for it (got %d)", count_final(0x29));
        CHECK(count_final(0x37) == 0, "A completes: B is not done, no ACK for it (got %d)", count_final(0x37));
        nout = 0;
        phone_ack();
        phone_ack();
        phone_title();
        CHECK(count_final(0x37) == 0, "one title of two: no ACK for B yet (got %d)", count_final(0x37));
        phone_title();  // B is done
        CHECK(!co_busy(&order) && count_final(0x37) == 1 && count_final(0x29) == 0,
              "B completes: exactly its final ACK (busy %d, 37: %d, 29: %d)", co_busy(&order), count_final(0x37),
              count_final(0x29));

        // A completes while the mode is off: nothing is sent, and nothing is left over for the next command.
        car(&c, next, sizeof(next));
        phone_ack();
        car(&c, exitm, sizeof(exitm));
        nout = 0;
        phone_title();
        CHECK(!co_busy(&order) && count_final(0x29) == 0, "A completes outside the mode: no ACK (got %d)", count_final(0x29));
        car(&c, enter, sizeof(enter));
        car(&c, next, sizeof(next));
        nout = 0;
        phone_ack();
        phone_title();
        CHECK(count_final(0x29) == 1, "the next command: its own final ACK (got %d)", count_final(0x29));

        // A command answered at its arrival (outside the list) while A is still running: its own ACK at once, then none for A.
        car(&c, next, sizeof(next));
        phone_ack();
        car(&c, exitm, sizeof(exitm));
        car(&c, enter, sizeof(enter));
        car(&c, outside, sizeof(outside));
        CHECK(count_final(0x37) == 1, "outside the list: answered at once (got %d)", count_final(0x37));
        nout = 0;
        phone_title();
        CHECK(!co_busy(&order) && count_final(0x29) == 0 && count_final(0x37) == 0, "then A completes: no ACK (29: %d, 37: %d)",
              count_final(0x29), count_final(0x37));
        car(&c, exitm, sizeof(exitm));
        joined = false;
    }

    if (!failures) printf("OK: all ext tests passed\n");
    return failures ? 1 : 0;
}
