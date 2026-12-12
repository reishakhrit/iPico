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


// The press window of the car's Previous and Next (IPICO-190), pure: a second press within 10 s with no track change.
// ams_press_count: 0 = not a repeat (a new series: one AMS Previous from the caller), 1 = repeat, send one more Previous
// (under 2500 ms, the phone is still inside its 3 s), 2 = repeat, send two (2500 to 10000 ms: the first restarts the track).
// Press window constants (IPICO-190, owner's decision): the second press within this window is a repeat; below AMS_PREV_ONE_BELOW_MS
// the phone is still inside its 3 s and one AMS Previous goes back, from there to the window's end two are sent.
#define AMS_PRESS_WINDOW_MS 10000u
int ams_press_count(bool series_open, bool track_changed, uint32_t est_pos_ms);
// The phone's position now, from its last PlaybackInfo: elapsed + (now - info time) while playing, elapsed when paused (IPICO-190).
uint32_t ams_est_position(uint32_t elapsed_ms, uint32_t info_time_ms, uint32_t now_ms, bool playing);
// ams_next_repeat: a second radio Next before the title came, within 10 s: one more AMS Next.
bool ams_next_repeat(bool series_open, bool title_arrived, uint32_t delta_ms);

// A radio Toggle that comes right after the phone's own stream change (start or pause) is its echo, not a button press (IPICO-190):
// true when has_stream and less than 2000 ms passed (wrap-safe). The toggle is then dropped.
bool toggle_is_echo(uint32_t now_ms, uint32_t last_stream_ms, bool has_stream);


#endif
