#include "aac_latm.h"

#include <string.h>

// Parsing of AudioMuxElement (A2DP AAC = LATM, muxConfigPresent=1): 1-bit useSameStreamMux; if 0 — the packet carries a StreamMuxConfig
// (iPhone sends it in each packet, audioMuxVersion=1, 22-bit ASC); then PayloadLengthInfo (bytes, 0xFF — continuation) and frame,
// It can be shifted by an arbitrary number of bits, so we copy it aligned into a static buffer.
typedef struct { const uint8_t *p; uint32_t nbits, pos; bool err; } br_t;
static uint32_t br_get(br_t *b, int n) {
    uint32_t v = 0;
    while (n-- > 0) {
        if (b->pos >= b->nbits) { b->err = true; return 0; }
        v = (v << 1) | ((b->p[b->pos >> 3] >> (7 - (b->pos & 7))) & 1u);
        b->pos++;
    }
    return v;
}
static uint32_t br_latm_value(br_t *b) {
    uint32_t n = br_get(b, 2), v = 0;
    for (uint32_t i = 0; i <= n; i++) v = (v << 8) | br_get(b, 8);
    return v;
}

static uint8_t frame_buf[2048];

bool aac_latm_from_rtp(const uint8_t *pkt, uint32_t size, const uint8_t **frame, uint32_t *len) {
    if (size < 13) return false;
    uint32_t hdr = 12 + 4u * (pkt[0] & 0x0F);  // CSRC
    if (pkt[0] & 0x10) {                        // RTP extension
        if (size < hdr + 4) return false;
        hdr += 4 + 4u * (uint32_t)((pkt[hdr + 2] << 8) | pkt[hdr + 3]);
    }
    if (size <= hdr) return false;
    br_t b = { pkt + hdr, (size - hdr) * 8u, 0, false };
    if (!br_get(&b, 1)) {  // useSameStreamMux == 0: parse StreamMuxConfig (one program, one layer, one frame)
        uint32_t ver = br_get(&b, 1);
        if (ver && br_get(&b, 1)) return false;          // audioMuxVersionA != 0 is not supported
        if (ver) br_latm_value(&b);                      // taraBufferFullness
        if (!br_get(&b, 1)) return false;                // allStreamsSameTimeFraming
        if (br_get(&b, 6) != 0) return false;            // numSubFrames: 1 frame is needed per packet
        if (br_get(&b, 4) != 0) return false;            // numProgram
        if (br_get(&b, 3) != 0) return false;            // numLayer
        if (!ver) return false;                          // version 0: the ASC length is unknown without parsing the ASC
        uint32_t asc = br_latm_value(&b);
        b.pos += asc;                                    // ASC and padding inside ascLen
        if (br_get(&b, 3) != 0) return false;            // frameLengthType 0
        br_get(&b, 8);                                   // latmBufferFullness
        if (br_get(&b, 1)) return false;                 // otherDataPresent is not supported.
        if (br_get(&b, 1)) br_get(&b, 8);                // crcCheckPresent → crc
        if (b.err) return false;
    }
    uint32_t flen = 0, t;
    do { t = br_get(&b, 8); flen += t; } while (t == 255 && !b.err);
    if (b.err || flen == 0 || flen > sizeof frame_buf || b.pos + flen * 8u > b.nbits) return false;
    if ((b.pos & 7) == 0) {
        memcpy(frame_buf, b.p + (b.pos >> 3), flen);
    } else {
        for (uint32_t i = 0; i < flen; i++) frame_buf[i] = (uint8_t)br_get(&b, 8);
    }
    *frame = frame_buf;
    *len = flen;
    return true;
}

uint32_t aac_latm_wrap_for_test(const uint8_t *frame, uint32_t len, uint8_t *out) {
    memset(out, 0, 12);
    out[0] = 0x80;  // RTP version of 2, without CSRC and extension
    out[1] = 0x60;
    uint8_t body[2200];
    uint32_t n = 0, l = len;
    while (l >= 255) { body[n++] = 0xFF; l -= 255; }
    body[n++] = (uint8_t)l;
    memcpy(body + n, frame, len);
    n += len;
    // useSameStreamMux = 1, then body shifted by 1-bit
    uint32_t o = 12;
    out[o] = 0x80;
    for (uint32_t i = 0; i < n; i++) {
        out[o + i] |= (uint8_t)(body[i] >> 1);
        out[o + i + 1] = (uint8_t)(body[i] << 7);
    }
    return o + n + 1;
}
