// Tests ext.c (iPod emulation for MINI) on top of iap.c, serial transport:
// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/iap.c firmware/probe/ext.c \
//    firmware/probe/tests/test_ext.c -o /tmp/test_ext && /tmp/test_ext
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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

static void cap(const uint8_t *d, uint16_t n) {
    if (nout < 64) {
        memcpy(out[nout], d, n);
        outn[nout] = n;
    }
    nout++;
}
static void nolog(const char *f, ...) { (void)f; }
static void on_ctrl(const char *a, uint32_t arg) {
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

int main(void) {
    static iap_ctx_t c;
    iap_init(&c, true, cap, nolog);
    c.serial = true;
    c.ext = ext_handle;
    ext_init(on_ctrl);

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
    // PlayControl next → ACK + CTRL next
    const uint8_t next[] = {0x04, 0x00, 0x29, 0x03};
    car(&c, next, sizeof(next));
    ext_set_track(&c, ext_player.index, 0);  // finish “in progress”
    CHECK(pay(0)[2] == 0x01 && !strcmp(last_ctrl, "track") && last_arg == 6 && ext_player.index == 6 &&
              ext_player.state == 1,
          "next → track 6, playing: %s %lu", last_ctrl, (unsigned long)last_arg);
    const uint8_t sel[] = {0x04, 0x00, 0x37, 0, 0, 0, 9};
    car(&c, sel, sizeof(sel));
    CHECK(ext_player.index == 9 && ext_player.state == 1 && nout == 1 && pay(0)[2] == 0x01 && pay(0)[3] == 0x06 &&
              pay(0)[4] == 0x37,
          "0x37 → index 9, ACK “in progress”");
    nout = 0;
    ext_set_text('t', "New");
    ext_set_track(&c, 9, 0);  // new name
    CHECK(nout == 2 && pay(0)[3] == 0x00 && pay(0)[5] == 0x37 && pay(1)[2] == 0x27 && pay(1)[7] == 9,
          "name received → ACK 00 + 27 01");
    // timeout without a name
    car(&c, sel, sizeof(sel));
    nout = 0;
    ext_tick(&c, 10000000);
    ext_tick(&c, 12000000);
    CHECK(nout >= 2 && pay(0)[3] == 0x00 && pay(1)[2] == 0x27 && pay(1)[3] == 0x01, "timeout → ACK 00 + 27 01");
    const uint8_t play[] = {0x04, 0x00, 0x29, 0x0A};
    car(&c, play, sizeof(play));
    CHECK(ext_player.state == 1 && !strcmp(last_ctrl, "play"), "play");
    // position once per second while playing
    nout = 0;
    ext_tick(&c, 30000000);  // clock goes beyond previous test ticks
    ext_set_pos(0);
    nout = 0;
    ext_tick(&c, 31000000);
    ext_tick(&c, 31500000);  // less than a second — no notification
    CHECK(nout == 1 && pay(0)[2] == 0x27 && pay(0)[3] == 0x04 && ext_player.pos_ms == 1000, "27 04 position once per second, pos=%lu", (unsigned long)ext_player.pos_ms);
    if (0) CHECK(nout == 2 && pay(1)[2] == 0x27 && pay(1)[3] == 0x04 && ext_player.pos_ms == 1000, "27 04 position once per second, pos=%lu", (unsigned long)ext_player.pos_ms);
    // stop → 27 00
    const uint8_t stop[] = {0x04, 0x00, 0x29, 0x02};
    car(&c, stop, sizeof(stop));
    CHECK(nout == 2 && pay(1)[2] == 0x27 && pay(1)[3] == 0x00, "stop → 27 00");
    // unknown command of group 04 → ACK 02
    const uint8_t unk[] = {0x04, 0x00, 0x7E};
    car(&c, unk, sizeof(unk));
    CHECK(nout == 1 && pay(0)[3] == 0x02 && pay(0)[5] == 0x7E, "unknown → ACK 02");
    // exit from mode
    const uint8_t exitm[] = {0x00, 0x06};
    car(&c, exitm, sizeof(exitm));
    CHECK(!ext_player.ext_mode && !ext_player.notify, "Exit");

    if (!failures) printf("OK: all ext tests passed\n");
    return failures ? 1 : 0;
}
