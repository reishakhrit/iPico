// Volume tests, stage 1 (IPICO-130): AMS Player Volume parsing in ams.c.
// Host only, no hardware. Written before the implementation: they fail until the developer's branch exists.
// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/ams.c firmware/probe/tests/test_volume.c -o /tmp/test_volume
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ams.h"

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

// Entity Update for the Player entity (0), attribute Volume (2), flags 0, value text.
static bool vol_update(const char *val, ams_update_t *u) {
    uint8_t b[64];
    size_t l = strlen(val);
    b[0] = AMS_ENT_PLAYER;
    b[1] = AMS_PLAYER_VOLUME;
    b[2] = 0;
    memcpy(b + 3, val, l);
    u->permille = -2;  // sentinel: the parser must set it
    return ams_parse_update(b, 3 + l, u);
}

// Normal values: the iPhone sends a decimal text in 0..1 with a point.
static void test_volume_normal(void) {
    ams_update_t u;
    CHECK(vol_update("0.50", &u) && u.permille == 500, "0.50 -> 500, got %d", u.permille);
    CHECK(vol_update("0.5", &u) && u.permille == 500, "0.5 -> 500, got %d", u.permille);
    CHECK(vol_update("0.80", &u) && u.permille == 800, "0.80 -> 800, got %d", u.permille);
    CHECK(vol_update("0.20", &u) && u.permille == 200, "0.20 -> 200, got %d", u.permille);
    CHECK(vol_update("0.05", &u) && u.permille == 50, "0.05 -> 50, got %d", u.permille);
    // Forms the developer accepts: leading sign or point; rounded to permille
    CHECK(vol_update("+0.5", &u) && u.permille == 500, "+0.5 -> 500, got %d", u.permille);
    CHECK(vol_update(".5", &u) && u.permille == 500, ".5 -> 500, got %d", u.permille);
    CHECK(vol_update("0.0005", &u) && u.permille == 1, "0.0005 rounds to 1, got %d", u.permille);
}

// Boundaries: 0, 1, and values written with trailing zeros.
static void test_volume_boundaries(void) {
    ams_update_t u;
    CHECK(vol_update("0", &u) && u.permille == 0, "0 -> 0, got %d", u.permille);
    CHECK(vol_update("0.0", &u) && u.permille == 0, "0.0 -> 0, got %d", u.permille);
    CHECK(vol_update("0.00", &u) && u.permille == 0, "0.00 -> 0, got %d", u.permille);
    CHECK(vol_update("1", &u) && u.permille == 1000, "1 -> 1000, got %d", u.permille);
    CHECK(vol_update("1.0", &u) && u.permille == 1000, "1.0 -> 1000, got %d", u.permille);
    CHECK(vol_update("1.00", &u) && u.permille == 1000, "1.00 -> 1000, got %d", u.permille);
}

// Out of range: clamped to 0..1000, never above 1000.
static void test_volume_clamp(void) {
    ams_update_t u;
    CHECK(vol_update("1.5", &u) && u.permille == 1000, "1.5 clamps to 1000, got %d", u.permille);
    // A negative volume is not a valid phone volume: -1 (a 0 here would give the 4x makeup cap).
    CHECK(vol_update("-0.2", &u) && u.permille == -1, "-0.2 -> -1, got %d", u.permille);
}

// Malformed text: the update is accepted, but it carries no volume (-1). Never a wrong number.
static void test_volume_malformed(void) {
    ams_update_t u;
    CHECK(vol_update("x", &u) && u.permille == -1, "garbage x -> -1, got %d", u.permille);
    CHECK(vol_update("abc", &u) && u.permille == -1, "letters -> -1, got %d", u.permille);
    CHECK(vol_update("", &u) && u.permille == -1, "empty -> -1, got %d", u.permille);
    CHECK(vol_update("0,50", &u) && u.permille == -1, "comma decimal 0,50 -> -1, got %d", u.permille);
    CHECK(vol_update("1.0x", &u) && u.permille == -1, "trailing character 1.0x -> -1, got %d", u.permille);
    CHECK(vol_update("0.", &u) && u.permille == -1, "incomplete 0. -> -1, got %d", u.permille);
    CHECK(vol_update("-x", &u) && u.permille == -1, "sign without a number -x -> -1, got %d", u.permille);
}

// A value cut by the MTU (the flags bit is set): the flag is kept, and the volume is not trusted (-1).
static void test_volume_truncated_flag(void) {
    ams_update_t u;
    uint8_t b[] = {AMS_ENT_PLAYER, AMS_PLAYER_VOLUME, 0x01, '0', '.', '5'};
    CHECK(ams_parse_update(b, sizeof b, &u) && u.truncated, "truncated flag is kept");
    CHECK(u.permille == -1, "truncated volume 0.5 -> -1, got %d", u.permille);
}

// Other attributes and entities do not set a volume: permille is -1.
static void test_volume_other_updates(void) {
    ams_update_t u;
    uint8_t name_upd[] = {AMS_ENT_PLAYER, AMS_PLAYER_NAME, 0, '0', '.', '5', '0'};
    u.permille = -2;
    CHECK(ams_parse_update(name_upd, sizeof name_upd, &u) && u.permille == -1,
          "Player Name must not set a volume, got %d", u.permille);
    uint8_t pb_upd[] = {AMS_ENT_PLAYER, AMS_PLAYER_PLAYBACK_INFO, 0, '1', ',', '1', '.', '0', '0', '0', ',', '5', '.', '0'};
    u.permille = -2;
    CHECK(ams_parse_update(pb_upd, sizeof pb_upd, &u) && u.permille == -1,
          "PlaybackInfo must not set a volume, got %d", u.permille);
    uint8_t tr_upd[] = {AMS_ENT_TRACK, AMS_TRACK_TITLE, 0, '0', '.', '5'};
    u.permille = -2;
    CHECK(ams_parse_update(tr_upd, sizeof tr_upd, &u) && u.permille == -1,
          "Track Title must not set a volume, got %d", u.permille);
}

// IPICO-190: one Player registration with four attributes {Name, PlaybackInfo, Volume}: the second write for the
// same entity replaced the first list, so the volume is in the Player list (ams_sub_volume is removed).
static void test_player_subscription(void) {
    CHECK(sizeof ams_sub_player == 4, "ams_sub_player has 4 bytes, got %zu", sizeof ams_sub_player);
    CHECK(ams_sub_player[0] == AMS_ENT_PLAYER && ams_sub_player[1] == AMS_PLAYER_NAME &&
              ams_sub_player[2] == AMS_PLAYER_PLAYBACK_INFO && ams_sub_player[3] == AMS_PLAYER_VOLUME,
          "ams_sub_player = {Player, Name, PlaybackInfo, Volume}");
}

int main(void) {
    test_volume_normal();
    test_volume_boundaries();
    test_volume_clamp();
    test_volume_malformed();
    test_volume_truncated_flag();
    test_volume_other_updates();
    test_player_subscription();
    if (!failures) printf("OK: all volume tests passed\n");
    return failures ? 1 : 0;
}
