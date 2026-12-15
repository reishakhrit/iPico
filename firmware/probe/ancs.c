// ANCS notifications and the phone call table (IPICO-196): pure, see ancs.h. No log, no hardware.
#include "ancs.h"

static const char *const category_names[] = {
    "Other",         "IncomingCall",         "MissedCall",  "Voicemail", "Social",     "Schedule",
    "Email",         "News",                 "HealthAndFitness", "BusinessAndFinance", "Location",
    "Entertainment", "ActiveCall",
};

bool ancs_parse(const uint8_t *value, uint16_t len, ancs_note_t *out) {
    if (len < 8 || value[0] > ANCS_EVENT_REMOVED) return false;
    out->event = value[0];
    out->flags = value[1];
    out->category = value[2];
    out->category_count = value[3];
    out->uid = (uint32_t)value[4] | ((uint32_t)value[5] << 8) | ((uint32_t)value[6] << 16) | ((uint32_t)value[7] << 24);
    return true;
}

const char *ancs_event_name(uint8_t event) {
    switch (event) {
        case ANCS_EVENT_ADDED: return "added";
        case ANCS_EVENT_MODIFIED: return "modified";
        case ANCS_EVENT_REMOVED: return "removed";
        default: return "unknown";
    }
}

const char *ancs_category_name(uint8_t category) {
    if (category >= sizeof category_names / sizeof category_names[0]) return "unknown";
    return category_names[category];
}

static bool is_call(uint8_t category) {
    return category < 32u && ((1u << category) & ANCS_CALL_CATEGORIES) != 0;
}

static int find(const ancs_calls_t *c, uint32_t uid) {
    for (uint8_t i = 0; i < c->n; i++)
        if (c->uid[i] == uid) return i;
    return -1;
}

static void remove_at(ancs_calls_t *c, uint8_t i) {
    for (uint8_t k = (uint8_t)(i + 1); k < c->n; k++) c->uid[k - 1] = c->uid[k];
    c->n--;
}

void ancs_calls_reset(ancs_calls_t *c) {
    c->n = 0;
}

bool ancs_calls_apply(ancs_calls_t *c, const ancs_note_t *note) {
    if (!is_call(note->category)) return false;
    const int at = find(c, note->uid);
    if (note->event == ANCS_EVENT_REMOVED) {
        if (at < 0) return false;
        remove_at(c, (uint8_t)at);
        return true;
    }
    if (at >= 0) return false;
    if (c->n == ANCS_CALLS_MAX) remove_at(c, 0);  // full: the oldest call is forgotten
    c->uid[c->n++] = note->uid;
    return true;
}

bool ancs_call_active(const ancs_calls_t *c) {
    return c->n > 0;
}
