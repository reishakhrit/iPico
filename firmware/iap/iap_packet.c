// iAP packets 0x55: checksum, building and parsing.
#include "iap_internal.h"

#include <string.h>

// ---------------------------------------------------------------- General functions

uint8_t iap_checksum(const uint8_t *data, size_t len) {
    uint8_t sum = 0;
    for (size_t i = 0; i < len; i++) sum = (uint8_t)(sum + data[i]);
    return (uint8_t)(0u - sum);
}

size_t iap_build_packet(const uint8_t *payload, size_t len, uint8_t *out, size_t out_max) {
    if (len == 0 || len > 0xFFFF) return 0;
    size_t hdr = (len > 256) ? 3 : 1;  // as in packet.go: largePacketMinLen = 256
    size_t total = 1 + hdr + len + 1;
    if (total > out_max) return 0;
    out[0] = 0x55;
    if (hdr == 3) {
        out[1] = 0x00;
        out[2] = (uint8_t)(len >> 8);
        out[3] = (uint8_t)len;
    } else {
        out[1] = (uint8_t)len;
    }
    memcpy(out + 1 + hdr, payload, len);
    out[1 + hdr + len] = iap_checksum(out + 1, hdr + len);
    return total;
}

int iap_parse_packet(const uint8_t *buf, size_t len, const uint8_t **payload, size_t *plen,
                     size_t *consumed) {
    size_t i = 0;
    while (i < len && buf[i] != 0x55) i++;
    if (i >= len) {
        *consumed = len;
        return 0;
    }
    const uint8_t *p = buf + i + 1;
    size_t left = len - i - 1;
    size_t off, n;
    if (left < 3) {
        *consumed = len;
        return -1;
    }
    if (p[0] == 0x00) {
        off = 3;
        n = ((size_t)p[1] << 8) | p[2];
    } else {
        off = 1;
        n = p[0];
    }
    size_t pkt = off + n + 1;
    if (pkt > left) {
        *consumed = len;
        return -1;
    }
    if (iap_checksum(p, pkt) != 0x00) {  // the sum of all bytes from length to checksum = 0
        *consumed = i + 1 + pkt;
        return -1;
    }
    *payload = p + off;
    *plen = n;
    *consumed = i + 1 + pkt;
    return 1;
}
