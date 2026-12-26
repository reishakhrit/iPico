// Shared inside firmware/ext/ only: the state and the functions that more than one ext*.c file uses.
// Everything else stays static in its own file; the public API is ext.h.
#ifndef EXT_INTERNAL_H
#define EXT_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ext.h"

// Track change on a car command (IPICO-190): ACK "executed" (06) at once; the final ACK 00 goes out when the phone has
// accepted the command (ext_track_settled). The title reaches the car by the track notification (27 01) when it arrives.
// The final ACKs of the car's track commands, owed in arrival order (IPICO-191: several orders may wait at once).
// Bound of the owed final ACKs. Owed at once: the running order and up to CO_QUEUE_MAX (4) queued ones, and a dropped
// order is settled by bt/ at once; so at most 5 are owed in the car. A ninth (not reachable there) is not recorded.
#define PEND_MAX 8u
#define PEND_SILENT 0u  // an owed entry of an ended Extended mode: it is settled without a reply (no command has this id)

// ext.c
void ctrl(const char *action, uint32_t arg);

// ext_send.c
void put32(uint8_t *p, uint32_t v);
uint32_t get32(const uint8_t *p);
void send4(iap_ctx_t *c, uint8_t cmd, const uint8_t *d, size_t dn);
void ack4(iap_ctx_t *c, uint8_t status, uint8_t cmd);
void send4_str(iap_ctx_t *c, uint8_t cmd, const char *s);
void send4_u32(iap_ctx_t *c, uint8_t cmd, uint32_t v);
void send0(iap_ctx_t *c, uint8_t cmd, const uint8_t *d, size_t dn);
void ack0(iap_ctx_t *c, uint8_t status, uint8_t cmd);
void notify_track(iap_ctx_t *c);
void notify_pos(iap_ctx_t *c);

// ext_reply.c
extern uint8_t seek_dir;
extern uint8_t pend_cmds[PEND_MAX];
extern uint8_t pend_n;
void seek_reply(iap_ctx_t *c, uint8_t code);
void pending_start(iap_ctx_t *c, uint8_t cmd);

// ext_remote.c
bool handle_ext(iap_ctx_t *c, uint8_t cmd, const uint8_t *d, size_t dn);

#endif
