// ANCS notifications and the phone call table (IPICO-196): pure, no hardware, no BTstack.
// bt/bt_ams.c subscribes to ANCS Notification Source on the phone's connection and passes every 8-byte value to ancs_parse().
// Calls: a call notification (Incoming Call, Active Call) is kept in the table while it is on the phone; while the table
// is not empty, the radio's Toggle and other commands are not written to the phone (bt/).
#ifndef ANCS_H
#define ANCS_H

#include <stdbool.h>
#include <stdint.h>

// EventID (byte 0 of the Notification Source value).
#define ANCS_EVENT_ADDED 0u
#define ANCS_EVENT_MODIFIED 1u
#define ANCS_EVENT_REMOVED 2u

// EventFlags (byte 1). Bit 2: the notification existed before the board subscribed (PreExisting).
#define ANCS_FLAG_PRE_EXISTING 0x04u

// CategoryID (byte 2) of the ANCS specification; 12 (Active Call) is not in the public list but iOS sends it.
enum {
    ANCS_CAT_OTHER = 0,
    ANCS_CAT_INCOMING_CALL = 1,
    ANCS_CAT_MISSED_CALL = 2,
    ANCS_CAT_VOICEMAIL = 3,
    ANCS_CAT_SOCIAL = 4,
    ANCS_CAT_SCHEDULE = 5,
    ANCS_CAT_EMAIL = 6,
    ANCS_CAT_NEWS = 7,
    ANCS_CAT_HEALTH_FITNESS = 8,
    ANCS_CAT_BUSINESS_FINANCE = 9,
    ANCS_CAT_LOCATION = 10,
    ANCS_CAT_ENTERTAINMENT = 11,
    ANCS_CAT_ACTIVE_CALL = 12,
};

// The categories whose notifications are phone calls: bit N set for category N.
#define ANCS_CALL_CATEGORIES ((1u << ANCS_CAT_INCOMING_CALL) | (1u << ANCS_CAT_ACTIVE_CALL))

#define ANCS_CALLS_MAX 4u  // calls kept at once; a further one replaces the oldest

// One Notification Source value: EventID, EventFlags, CategoryID, CategoryCount, NotificationUID (little endian).
typedef struct {
    uint8_t event;
    uint8_t flags;
    uint8_t category;
    uint8_t category_count;
    uint32_t uid;
} ancs_note_t;

typedef struct {
    uint32_t uid[ANCS_CALLS_MAX];  // UIDs of the call notifications on the phone, oldest first
    uint8_t n;
} ancs_calls_t;

// Parses one Notification Source value. False when it is shorter than 8 bytes or the EventID is unknown.
bool ancs_parse(const uint8_t *value, uint16_t len, ancs_note_t *out);

const char *ancs_event_name(uint8_t event);        // "added", "modified", "removed" or "unknown"
const char *ancs_category_name(uint8_t category);  // the name from the list above, or "unknown"

void ancs_calls_reset(ancs_calls_t *c);  // phone disconnect: no call is known

// Applies one notification to the table. Only call categories count: an added or modified call is kept (once),
// a removed call is forgotten. Returns true when the table changed.
bool ancs_calls_apply(ancs_calls_t *c, const ancs_note_t *note);

// A phone call is known: the table is not empty.
bool ancs_call_active(const ancs_calls_t *c);

#endif
