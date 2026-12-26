// Shared inside firmware/a2dp/ only: the state and the functions that more than one a2dp*.c file uses.
// Everything else stays static in its own file; the public API is a2dp.h.
#ifndef A2DP_INTERNAL_H
#define A2DP_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "a2dp.h"
#include "btstack.h"

typedef enum { CODEC_NONE, CODEC_SBC, CODEC_AAC } codec_t;

// AAC-LC (FFmpeg decoder, see docs/aac.md). Information element of the A2DP codec (6 bytes):
//  [0] object types: 0x80 MPEG-2 AAC LC, 0x40 MPEG-4 AAC LC (bit 0 — DRC, not used)
//  [1] frequencies, bit 0 = 44100;  [2] bit 7 = 48000, bits 3..2: 0x08 — 1 channel, 0x04 — 2 channels
//  [3..5] VBR (bit 7) and maximum bitrate (23 bits): 0x04E200 = 320000 bits per second
// phone endpoint capabilities (source) are collected when we connect (BTstack explicit codec selection mode)
typedef struct {
    bool have_aac, have_sbc;
    uint8_t aac_seid, aac_obj, aac_ch, aac_vbr;
    uint32_t aac_freq, aac_bitrate;
    uint8_t sbc_seid, sbc_freq, sbc_ch, sbc_block, sbc_sub, sbc_alloc, sbc_maxbp, sbc_minbp;
} a2dp_rcap_t;

// Cumulative from the start of the stream (unlike st, it is not reset every 10 s)
typedef struct {
    uint32_t pkts, lost, slow50, max_gap_us;
    uint32_t start_ms;
} a2dp_tot_t;

// a2dp.c
extern bool ep_ready;
extern uint16_t a2dp_cid;

// a2dp_codec.c
extern a2dp_rcap_t rcap;
extern bool last_cfg_aac;
extern bool aac_explicit;
extern bool force_sbc;
extern avdtp_stream_endpoint_t *aac_ep;
extern uint8_t aac_seid;
extern bool aac_enabled;
extern int aac_pending;
extern codec_t active_codec;
void apply_aac(bool on);
void choose_codec(uint16_t cid);

// a2dp_media.c
extern bool aac_active;
extern uint32_t aac_rate, aac_ch;
extern uint32_t aac_frames_ok, aac_frames_err, aac_wrap_err, aac_frames_zero, aac_dbg_n;
extern bool decoder_ready;
extern uint32_t media_packets, media_bytes, pcm_blocks;
extern a2dp_tot_t tot;
extern bool have_seq;
void decoder_start(void);
void media_handler(uint8_t seid, uint8_t *packet, uint16_t size);

// a2dp_trace.c
extern const hci_dump_t trace_impl;

// a2dp_avrcp.c
void avrcp_general_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size);
void avrcp_target_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size);

#endif
