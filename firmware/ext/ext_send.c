// Packets to the radio: lingo 0x04 and 0x00 replies, ACKs and notifications.
#include "ext_internal.h"

#include <string.h>

// ---------------------------------------------------------------- Sending

void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

// Reply of group 0x04: 04 00 <cmd> <data…>
void send4(iap_ctx_t *c, uint8_t cmd, const uint8_t *d, size_t dn) {
    uint8_t b[8 + EXT_STR_MAX + 8];
    if (dn > sizeof(b) - 3) dn = sizeof(b) - 3;
    b[0] = 0x04;
    b[1] = 0x00;
    b[2] = cmd;
    if (dn) memcpy(b + 3, d, dn);
    iap_send_payload(c, b, 3 + dn);
}

void ack4(iap_ctx_t *c, uint8_t status, uint8_t cmd) {
    const uint8_t d[3] = {status, 0x00, cmd};
    send4(c, 0x01, d, 3);
}

void send4_str(iap_ctx_t *c, uint8_t cmd, const char *s) { send4(c, cmd, (const uint8_t *)s, strlen(s) + 1); }

void send4_u32(iap_ctx_t *c, uint8_t cmd, uint32_t v) {
    uint8_t d[4];
    put32(d, v);
    send4(c, cmd, d, 4);
}

// Reply of group 0x00: 00 <cmd> <data…>
void send0(iap_ctx_t *c, uint8_t cmd, const uint8_t *d, size_t dn) {
    uint8_t b[80];
    if (dn > sizeof(b) - 2) dn = sizeof(b) - 2;
    b[0] = 0x00;
    b[1] = cmd;
    if (dn) memcpy(b + 2, d, dn);
    iap_send_payload(c, b, 2 + dn);
}

void ack0(iap_ctx_t *c, uint8_t status, uint8_t cmd) {
    const uint8_t d[2] = {status, cmd};
    send0(c, 0x02, d, 2);
}

void notify_track(iap_ctx_t *c) {
    if (!ext_player.notify) return;
    uint8_t d[5] = {0x01};
    put32(d + 1, ext_player.index);
    send4(c, 0x27, d, 5);
}

void notify_pos(iap_ctx_t *c) {
    if (!ext_player.notify) return;
    uint8_t d[5] = {0x04};
    put32(d + 1, ext_player.pos_ms);
    send4(c, 0x27, d, 5);
}
