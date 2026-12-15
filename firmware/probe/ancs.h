// Phone call table from the iPhone's ANCS notifications (IPICO-196): pure, no hardware, no BTstack.
// The board subscribes to ANCS Notification Source; every 8-byte notification is fed to ancs_on_source().
// While the table is not empty a phone call runs (ringing, held or active): the radio's Toggle is not passed to the phone.
// Categories: Incoming Call (1) and Active Call (12, not in the public ANCS spec; seen on iOS by secondary reports).
#ifndef ANCS_H
#define ANCS_H

#include <stdbool.h>
#include <stdint.h>

#define ANCS_CATEGORY_INCOMING_CALL 1u
#define ANCS_CATEGORY_ACTIVE_CALL 12u
#define ANCS_CALLS_MAX 4u  // calls kept at once; a further one replaces the oldest

// EventID values of the Notification Source (byte 0).
#define ANCS_EVENT_ADDED 0u
#define ANCS_EVENT_MODIFIED 1u
#define ANCS_EVENT_REMOVED 2u

typedef struct {
    uint32_t uid[ANCS_CALLS_MAX];  // UIDs of the call notifications on the phone, oldest first
    uint8_t n;
} ancs_calls_t;

void ancs_calls_reset(ancs_calls_t *c);  // phone disconnect: no call is known

// One Notification Source value (8 bytes: EventID, EventFlags, CategoryID, CategoryCount, UID little endian).
// Added or modified call notification: its UID is kept. Removed call notification: its UID is forgotten.
// Other categories are ignored. Returns true when the table changed.
bool ancs_on_source(ancs_calls_t *c, const uint8_t *value, uint16_t len);

// A phone call is known: the table is not empty. The radio's Toggle is then not passed to the phone.
bool ancs_call_active(const ancs_calls_t *c);

#endif
