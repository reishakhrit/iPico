// Apple Media Service (AMS): Entity Update Notifications from iPhone and Line Conversion
// UTF-8 → ASCII (Cyrillic transliteration, Latin with diacritics). Does not depend on hardware — tests/test_ams.c.
// Specification: Apple's "Apple Media Service Reference."
#ifndef AMS_H
#define AMS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// AMS entities and attributes
enum { AMS_ENT_PLAYER = 0, AMS_ENT_QUEUE = 1, AMS_ENT_TRACK = 2 };
enum { AMS_PLAYER_NAME = 0, AMS_PLAYER_PLAYBACK_INFO = 1, AMS_PLAYER_VOLUME = 2 };
enum { AMS_QUEUE_INDEX = 0, AMS_QUEUE_COUNT = 1, AMS_QUEUE_SHUFFLE = 2, AMS_QUEUE_REPEAT = 3 };
enum { AMS_TRACK_ARTIST = 0, AMS_TRACK_ALBUM = 1, AMS_TRACK_TITLE = 2, AMS_TRACK_DURATION = 3 };
// Remote Command commands
enum { AMS_CMD_PLAY = 0, AMS_CMD_PAUSE = 1, AMS_CMD_TOGGLE = 2, AMS_CMD_NEXT = 3, AMS_CMD_PREV = 4 };

#define AMS_TEXT_MAX 64

// What changed after one notification?
typedef struct {
    uint8_t entity, attr;
    bool truncated;               // iPhone trimmed the value (it did not fit in the MTU).
    char text[AMS_TEXT_MAX + 1];  // value already in ASCII
    // parsed numbers (if applicable)
    int state;          // PlaybackInfo: 0 pause, 1 playing, 2 rewind, 3 forward; -1 — none
    uint32_t ms;        // PlaybackInfo: position; Duration: length
    uint32_t number;    // Queue Index/Count
    int permille;       // Player Volume: 0..1000 (the phone's volume, from text 0..1); -1 — not a volume update
} ams_update_t;

// Parse an Entity Update notification: [EntityID, AttributeID, Flags, UTF-8 value…]. false — garbage.
bool ams_parse_update(const uint8_t *v, size_t n, ams_update_t *out);

// UTF-8 → printable ASCII: Cyrillic transliterated, Ä→Ae etc.; anything else — "_". Returns length.
size_t ams_to_ascii(const uint8_t *in, size_t n, char *out, size_t outmax);

// Entity Update subscription packets: Player (name, state), Queue (number, count), Track (everything).
extern const uint8_t ams_sub_player[4];  // Player: name, playback info, volume (one registration: see ams.c)
extern const uint8_t ams_sub_queue[5];  // index, count, shuffle, repeat (all logged as MARK BT AMS 1/<attr>)
extern const uint8_t ams_sub_track[5];

// A title update is a new track only when it is a different title (IPICO-190). Spaces around both titles are ignored. The same
// track comes with other forms of its title: extended ("... - artist") or truncated; those are not a new track.
bool title_is_new_track(const char *old_title, const char *new_title);


// The phone's position now, from its last PlaybackInfo: elapsed + (now - info time) while playing, elapsed when paused (IPICO-190).
uint32_t ams_est_position(uint32_t elapsed_ms, uint32_t info_time_ms, uint32_t now_ms, bool playing);

// How the board reaches the radio's goal with AMS commands (IPICO-191). START = PlayControl Previous ("to the start of the
// track"); GOTO = select of an index or PlayControl Next.
typedef enum { AMS_RADIO_START = 0, AMS_RADIO_GOTO = 1 } ams_radio_kind_t;
typedef enum { AMS_PLAN_NONE = 0, AMS_PLAN_NEXT = 1, AMS_PLAN_PREV = 2 } ams_plan_dir_t;
// Returns the number of AMS commands to send (0 = none); *dir tells which one. diff = the radio's target minus C (the number
// the board holds for the track on the phone), in tracks; t_forward = T (phone-side switches just before the radio's command);
// pos_ms = P (the phone's estimated position, ams_est_position). P >= 3500 ms adds one Previous (the first one restarts).
// From this position on the phone's first Previous only restarts the track (IPICO-191): one more is planned.
#define AMS_RESTART_FROM_MS 3500u
int ams_cmd_plan(ams_radio_kind_t kind, int32_t diff, uint32_t t_forward, uint32_t pos_ms, ams_plan_dir_t *dir);

// True if a 'back' select (diff < 0) must be ignored: it arrives within 500 ms (inclusive) after our last 27 01, and no select
// was ignored for that 27 01 yet (IPICO-191). Wrap-safe unsigned subtraction.
bool ams_ignore_back_select(int32_t diff, bool have_27_01, uint32_t now_ms, uint32_t last_27_01_ms, bool already_ignored);

// A radio Toggle that comes right after the phone's own stream change (start or pause) is its echo, not a button press (IPICO-190):
// true when has_stream and less than 2000 ms passed (wrap-safe). The toggle is then dropped.
bool toggle_is_echo(uint32_t now_ms, uint32_t last_stream_ms, bool has_stream);


#endif
