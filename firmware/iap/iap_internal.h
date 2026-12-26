// Shared inside firmware/iap/ only: the state and the functions that more than one iap*.c file uses.
// Everything else stays static in its own file; the public API is iap.h.
#ifndef IAP_INTERNAL_H
#define IAP_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "iap.h"

// iap_send.c
void send_general(iap_ctx_t *ctx, uint8_t cmd, int32_t trx, const uint8_t *data, size_t dlen);
void ack(iap_ctx_t *ctx, int32_t trx, uint8_t status, uint8_t cmd);

// iap_general.c
void handle_general(iap_ctx_t *ctx, uint8_t cmd, const uint8_t *body, size_t blen);

#endif
