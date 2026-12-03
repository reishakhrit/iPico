#include "aac_latm.h"

#include <string.h>

// AudioMuxElement at muxConfigPresent=0 and one frame: PayloadLengthInfo (sum bytes, 0xFF — continuation), then frame.
bool aac_latm_from_rtp(const uint8_t *pkt, uint32_t size, const uint8_t **frame, uint32_t *len) {
    if (size < 13) return false;
    uint32_t hdr = 12 + 4u * (pkt[0] & 0x0F);  // CSRC
    if (pkt[0] & 0x10) {                        // RTP extension
        if (size < hdr + 4) return false;
        hdr += 4 + 4u * (uint32_t)((pkt[hdr + 2] << 8) | pkt[hdr + 3]);
    }
    if (size <= hdr) return false;
    const uint8_t *p = pkt + hdr;
    uint32_t left = size - hdr, flen = 0;
    uint8_t b;
    do {
        if (!left) return false;
        b = *p++;
        left--;
        flen += b;
    } while (b == 0xFF);
    if (flen == 0 || flen > left) return false;
    *frame = p;
    *len = flen;
    return true;
}

uint32_t aac_latm_wrap_for_test(const uint8_t *frame, uint32_t len, uint8_t *out) {
    uint32_t o = 0;
    memset(out, 0, 12);
    out[0] = 0x80;  // RTP version of 2, without CSRC and extension
    out[1] = 0x60;
    o = 12;
    uint32_t l = len;
    while (l >= 255) { out[o++] = 0xFF; l -= 255; }
    out[o++] = (uint8_t)l;
    memcpy(out + o, frame, len);
    return o + len;
}
