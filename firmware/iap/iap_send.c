// Sending to the radio: HID reports or the serial port, General lingo commands.
#include "iap_internal.h"

#include <string.h>

// ---------------------------------------------------------------- Sending

static void send_frame(iap_ctx_t *ctx, const uint8_t *frame, size_t len) {
    if (ctx->serial) {
        // Sequential iAP: byte synchronization 0xFF before the 0x55 packet ...
        uint8_t out[IAP_REPORT_MAX];
        if (len + 1 > sizeof(out)) {  // one serial write is one piece: a longer frame cannot be split (IPICO-210)
            ctx->log("iap> serial: frame of %u bytes is longer than the limit of %u, not sent", (unsigned)len,
                     (unsigned)(sizeof(out) - 1));
            return;
        }
        out[0] = 0xFF;
        memcpy(out + 1, frame, len);
        ctx->send(out, (uint16_t)(len + 1));
        return;
    }
    // Splitting into Input reports 0x01–0x04 (12/14/20/63 bytes without ID; data = length − 1).
    // Variant “HS”: 0x01–0x0C, 5…767 bytes without ID.
    static const uint16_t lens_fs[4] = {12, 14, 20, 63};
    static const uint16_t lens_hs[12] = {5, 9, 13, 17, 25, 49, 95, 193, 257, 385, 513, 767};
    const uint16_t *lens = ctx->hid_hs ? lens_hs : lens_fs;
    int count = ctx->hid_hs ? 12 : 4;
    size_t off = 0;
    while (off < len) {
        size_t left = len - off;
        int k = 0;
        while (k < count - 1 && (size_t)(lens[k] - 1) < left) k++;
        size_t cap = (size_t)(lens[k] - 1);
        size_t n = left < cap ? left : cap;
        uint8_t lc;
        if (left > cap)
            lc = (off == 0) ? 0x02 : 0x03;  // more to come
        else
            lc = (off == 0) ? 0x00 : 0x01;  // one part / last
        uint8_t rep[IAP_REPORT_MAX];
        memset(rep, 0, sizeof(rep));
        rep[0] = (uint8_t)(k + 1);
        rep[1] = lc;
        memcpy(rep + 2, frame + off, n);
        ctx->send(rep, (uint16_t)(1 + lens[k]));
        off += n;
    }
}

// Send a General lingo command. trx < 0 — without a transaction number.
void send_general(iap_ctx_t *ctx, uint8_t cmd, int32_t trx, const uint8_t *data, size_t dlen) {
    uint8_t payload[300];
    size_t n = 0;
    payload[n++] = 0x00;
    payload[n++] = cmd;
    if (trx >= 0) {
        payload[n++] = (uint8_t)(trx >> 8);
        payload[n++] = (uint8_t)trx;
    }
    if (dlen > sizeof(payload) - n) dlen = sizeof(payload) - n;
    if (dlen) memcpy(payload + n, data, dlen);
    n += dlen;

    uint8_t frame[320];
    size_t flen = iap_build_packet(payload, n, frame, sizeof(frame));
    if (!flen) return;
    ctx->packets_tx++;
    ctx->log("iap> 00:%02X %s trx=%s%ld len=%u", cmd, iap_general_cmd_name(cmd),
             trx < 0 ? "-" : "", trx < 0 ? 0L : (long)trx, (unsigned)dlen);
    send_frame(ctx, frame, flen);
}

void iap_send_request_identify(iap_ctx_t *ctx) { send_general(ctx, 0x00, -1, NULL, 0); }

bool iap_send_payload(iap_ctx_t *ctx, const uint8_t *payload, size_t len) {
    uint8_t frame[IAP_FRAME_MAX];
    size_t flen = iap_build_packet(payload, len, frame, sizeof(frame));
    if (!flen) return false;
    ctx->packets_tx++;
    send_frame(ctx, frame, flen);
    return true;
}

void ack(iap_ctx_t *ctx, int32_t trx, uint8_t status, uint8_t cmd) {
    uint8_t d[2] = {status, cmd};
    send_general(ctx, 0x02, trx, d, 2);
}
