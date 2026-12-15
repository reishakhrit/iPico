// Phone call table from ANCS notifications (IPICO-196): pure, see ancs.h. No log, no hardware.
#include "ancs.h"

static bool is_call_category(uint8_t category) {
    return category == ANCS_CATEGORY_INCOMING_CALL || category == ANCS_CATEGORY_ACTIVE_CALL;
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

bool ancs_on_source(ancs_calls_t *c, const uint8_t *value, uint16_t len) {
    if (len < 8) return false;
    const uint8_t event = value[0];
    const uint8_t category = value[2];
    if (!is_call_category(category)) return false;
    const uint32_t uid = (uint32_t)value[4] | ((uint32_t)value[5] << 8) | ((uint32_t)value[6] << 16) |
                         ((uint32_t)value[7] << 24);
    const int at = find(c, uid);
    if (event == ANCS_EVENT_REMOVED) {
        if (at < 0) return false;
        remove_at(c, (uint8_t)at);
        return true;
    }
    if (event != ANCS_EVENT_ADDED && event != ANCS_EVENT_MODIFIED) return false;
    if (at >= 0) return false;
    if (c->n == ANCS_CALLS_MAX) remove_at(c, 0);  // full: the oldest call is forgotten
    c->uid[c->n++] = uid;
    return true;
}

bool ancs_call_active(const ancs_calls_t *c) {
    return c->n > 0;
}
