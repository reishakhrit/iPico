// Parsing of the A2DP-AAC payload: RTP (12 bytes + CSRC) → LATM (muxConfigPresent = 0, one frame) → raw AAC frame.
// Pure logic without dependencies, tested by a Mac test (aac/test_host.sh).
#ifndef AAC_LATM_H
#define AAC_LATM_H

#include <stdbool.h>
#include <stdint.h>

// RTP packet of A2DP media → index and length of the raw AAC frame inside the packet; false — packet not parsed.
bool aac_latm_from_rtp(const uint8_t *pkt, uint32_t size, const uint8_t **frame, uint32_t *len);

// For tests only: pack a raw frame into RTP+LATM (as the source does). Returns the packet length.
uint32_t aac_latm_wrap_for_test(const uint8_t *frame, uint32_t len, uint8_t *out);

#endif
