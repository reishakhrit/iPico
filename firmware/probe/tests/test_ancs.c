// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/ancs.c firmware/probe/tests/test_ancs.c
// IPICO-196: ANCS notifications and the phone call table, pure module ancs.c. Rules (ancs.h): an added or modified call
// notification (categories 1 Incoming Call and 12 Active Call) is kept once; a removed one is forgotten; the table is
// not empty while a call runs; other categories do not touch it.
#include <stdio.h>
#include <string.h>

#include "ancs.h"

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

// Builds one 8-byte Notification Source value: EventID, EventFlags, CategoryID, CategoryCount, UID little endian.
static void make(uint8_t v[8], uint8_t event, uint8_t flags, uint8_t category, uint32_t uid) {
    v[0] = event;
    v[1] = flags;
    v[2] = category;
    v[3] = 1;
    v[4] = (uint8_t)uid;
    v[5] = (uint8_t)(uid >> 8);
    v[6] = (uint8_t)(uid >> 16);
    v[7] = (uint8_t)(uid >> 24);
}

// Parses and applies one value; returns the result of ancs_calls_apply (false when parsing failed).
static bool feed(ancs_calls_t *c, uint8_t event, uint8_t flags, uint8_t category, uint32_t uid) {
    uint8_t v[8];
    ancs_note_t n;
    make(v, event, flags, category, uid);
    if (!ancs_parse(v, 8, &n)) return false;
    return ancs_calls_apply(c, &n);
}

int main(void) {
    ancs_calls_t c;
    ancs_calls_reset(&c);
    CHECK(!ancs_call_active(&c), "empty table: no call");

    // 1. Parsing: fields and little-endian UID.
    {
        const uint8_t v[8] = {0x00, 0x05, 0x01, 0x02, 0x78, 0x56, 0x34, 0x12};
        ancs_note_t n;
        CHECK(ancs_parse(v, 8, &n), "a valid 8-byte value parses");
        CHECK(n.event == ANCS_EVENT_ADDED && n.flags == 0x05 && n.category == ANCS_CAT_INCOMING_CALL && n.category_count == 2 &&
                  n.uid == 0x12345678u,
              "fields: event %u flags %u category %u count %u uid %lx", n.event, n.flags, n.category, n.category_count,
              (unsigned long)n.uid);
        const uint8_t shortv[7] = {0, 0, 1, 1, 1, 1, 1};
        CHECK(!ancs_parse(shortv, 7, &n), "7 bytes are refused");
        const uint8_t badev[8] = {3, 0, 1, 1, 1, 0, 0, 0};
        CHECK(!ancs_parse(badev, 8, &n), "an unknown EventID is refused");
    }

    // 2. Names for the STAT line.
    CHECK(!strcmp(ancs_event_name(ANCS_EVENT_ADDED), "added") && !strcmp(ancs_event_name(ANCS_EVENT_MODIFIED), "modified") &&
              !strcmp(ancs_event_name(ANCS_EVENT_REMOVED), "removed") && !strcmp(ancs_event_name(7), "unknown"),
          "event names");
    CHECK(!strcmp(ancs_category_name(ANCS_CAT_INCOMING_CALL), "IncomingCall") &&
              !strcmp(ancs_category_name(ANCS_CAT_ACTIVE_CALL), "ActiveCall") &&
              !strcmp(ancs_category_name(ANCS_CAT_OTHER), "Other") && !strcmp(ancs_category_name(200), "unknown"),
          "category names");

    // 3. Incoming call added, then removed (answered or rejected): active, then not.
    CHECK(feed(&c, ANCS_EVENT_ADDED, 0x01, ANCS_CAT_INCOMING_CALL, 10), "incoming call added changes the table");
    CHECK(ancs_call_active(&c), "a ringing call is active");
    CHECK(feed(&c, ANCS_EVENT_REMOVED, 0x00, ANCS_CAT_INCOMING_CALL, 10), "incoming call removed changes the table");
    CHECK(!ancs_call_active(&c), "the call is not active after it was removed");

    // 4. Active Call (12) added and removed: the current call keeps the table non-empty.
    CHECK(feed(&c, ANCS_EVENT_ADDED, 0x01, ANCS_CAT_ACTIVE_CALL, 20), "active call added");
    CHECK(ancs_call_active(&c), "an active call is active");
    CHECK(feed(&c, ANCS_EVENT_REMOVED, 0x00, ANCS_CAT_ACTIVE_CALL, 20), "active call removed");
    CHECK(!ancs_call_active(&c), "no call after the active call is removed");

    // 5. PreExisting: a call that was on the phone before the board subscribed (flag 0x04) is kept like any added call.
    CHECK(feed(&c, ANCS_EVENT_ADDED, ANCS_FLAG_PRE_EXISTING, ANCS_CAT_ACTIVE_CALL, 30), "pre-existing active call added");
    CHECK(ancs_call_active(&c), "a call that was running before the connection is active");
    CHECK(feed(&c, ANCS_EVENT_REMOVED, 0x00, ANCS_CAT_ACTIVE_CALL, 30), "pre-existing call removed");
    CHECK(!ancs_call_active(&c), "pre-existing call gone");

    // 6. Modified: a call stays in the table once (no duplicate); a modified call that is not known is added.
    CHECK(feed(&c, ANCS_EVENT_ADDED, 0x01, ANCS_CAT_INCOMING_CALL, 40), "call 40 added");
    CHECK(!feed(&c, ANCS_EVENT_MODIFIED, 0x01, ANCS_CAT_INCOMING_CALL, 40), "modified call already known: no change");
    CHECK(c.n == 1, "one call after an add and a modify, n=%u", c.n);
    CHECK(feed(&c, ANCS_EVENT_MODIFIED, 0x01, ANCS_CAT_ACTIVE_CALL, 41), "modified call not known is added");
    CHECK(c.n == 2, "two calls, n=%u", c.n);
    CHECK(feed(&c, ANCS_EVENT_REMOVED, 0x00, ANCS_CAT_INCOMING_CALL, 40), "call 40 removed");
    CHECK(c.n == 1 && c.uid[0] == 41 && ancs_call_active(&c), "call 41 still active after 40 was removed");
    CHECK(!feed(&c, ANCS_EVENT_REMOVED, 0x00, ANCS_CAT_INCOMING_CALL, 99), "removal of an unknown call: no change");
    CHECK(feed(&c, ANCS_EVENT_REMOVED, 0x00, ANCS_CAT_ACTIVE_CALL, 41), "call 41 removed");
    CHECK(!ancs_call_active(&c), "table empty again");

    // 7. Other categories do not touch the table: none of them makes a call, and a removal of one does not end a call.
    CHECK(!feed(&c, ANCS_EVENT_ADDED, 0x00, ANCS_CAT_OTHER, 50), "category 0 (Other) is not a call");
    CHECK(!feed(&c, ANCS_EVENT_ADDED, 0x00, ANCS_CAT_MISSED_CALL, 51), "category 2 (Missed Call) is not a call");
    CHECK(!feed(&c, ANCS_EVENT_ADDED, 0x00, ANCS_CAT_SOCIAL, 52), "category 4 (Social) is not a call");
    CHECK(!feed(&c, ANCS_EVENT_ADDED, 0x00, ANCS_CAT_LOCATION, 53), "category 10 (Location) is not a call");
    CHECK(!feed(&c, ANCS_EVENT_ADDED, 0x00, ANCS_CAT_ENTERTAINMENT, 54), "category 11 (Entertainment) is not a call");
    CHECK(!feed(&c, ANCS_EVENT_ADDED, 0x00, 13, 55), "category 13 is not a call");
    CHECK(!feed(&c, ANCS_EVENT_ADDED, 0x00, 200, 56), "category 200 is not a call");
    CHECK(!ancs_call_active(&c), "no other category makes a call");
    CHECK(feed(&c, ANCS_EVENT_ADDED, 0x01, ANCS_CAT_INCOMING_CALL, 60), "call 60 added");
    CHECK(!feed(&c, ANCS_EVENT_REMOVED, 0x00, ANCS_CAT_SOCIAL, 60), "removal of a non-call notification with the same UID: no change");
    CHECK(ancs_call_active(&c), "the call is still active");

    // 8. Full table: a fifth call replaces the oldest one.
    ancs_calls_reset(&c);
    for (uint32_t u = 100; u < 100 + ANCS_CALLS_MAX; u++) CHECK(feed(&c, ANCS_EVENT_ADDED, 0, ANCS_CAT_INCOMING_CALL, u), "fill %lu", (unsigned long)u);
    CHECK(c.n == ANCS_CALLS_MAX, "table full, n=%u", c.n);
    CHECK(feed(&c, ANCS_EVENT_ADDED, 0, ANCS_CAT_INCOMING_CALL, 200), "a fifth call changes the table");
    CHECK(c.n == ANCS_CALLS_MAX && c.uid[0] == 101 && c.uid[ANCS_CALLS_MAX - 1] == 200, "the oldest (100) is replaced; first now %lu",
          (unsigned long)c.uid[0]);

    // 9. Phone disconnect: reset forgets every call.
    ancs_calls_reset(&c);
    CHECK(!ancs_call_active(&c), "reset clears the table");

    // 10. Call categories are one set: incoming call and active call only.
    CHECK(ANCS_CALL_CATEGORIES == ((1u << 1) | (1u << 12)), "the call category set is 1 and 12");

    if (!failures) printf("OK: all ANCS tests passed\n");
    return failures ? 1 : 0;
}
