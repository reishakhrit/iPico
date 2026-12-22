// iAP1 over USB HID for the radio probe.
// Values and logic of General lingo replies are carried over from the ipod program
// (Andrew Onyshchuk, MIT): https://github.com/oandrew/ipod
//   lingo-general/handler.go, lingo-general/general.go, cmd/ipod/general.go,
//   packet.go, crc.go, cmd.go, hid/hid.go, hid/report_def.go
// Differences from ipod are marked with the comment “Difference”.
#include "iap.h"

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

static const char *const general_names[0x67] = {
    [0x00] = "RequestIdentify",
    [0x02] = "ACK",
    [0x03] = "RequestRemoteUIMode",
    [0x04] = "ReturnRemoteUIMode",
    [0x05] = "EnterRemoteUIMode",
    [0x06] = "ExitRemoteUIMode",
    [0x07] = "RequestiPodName",
    [0x08] = "ReturniPodName",
    [0x09] = "RequestiPodSoftwareVersion",
    [0x0A] = "ReturniPodSoftwareVersion",
    [0x0B] = "RequestiPodSerialNum",
    [0x0C] = "ReturniPodSerialNum",
    [0x0D] = "RequestiPodModelNum",
    [0x0E] = "ReturniPodModelNum",
    [0x0F] = "RequestLingoProtocolVersion",
    [0x10] = "ReturnLingoProtocolVersion",
    [0x11] = "RequestTransportMaxPayloadSize",
    [0x12] = "ReturnTransportMaxPayloadSize",
    [0x13] = "IdentifyDeviceLingoes",
    [0x14] = "GetDevAuthenticationInfo",
    [0x15] = "RetDevAuthenticationInfo",
    [0x16] = "AckDevAuthenticationInfo",
    [0x17] = "GetDevAuthenticationSignature",
    [0x18] = "RetDevAuthenticationSignature",
    [0x19] = "AckDevAuthenticationStatus",
    [0x1A] = "GetiPodAuthenticationInfo",
    [0x1B] = "RetiPodAuthenticationInfo",
    [0x1C] = "AckiPodAuthenticationInfo",
    [0x1D] = "GetiPodAuthenticationSignature",
    [0x1E] = "RetiPodAuthenticationSignature",
    [0x1F] = "AckiPodAuthenticationStatus",
    [0x23] = "NotifyiPodStateChange",
    [0x24] = "GetiPodOptions",
    [0x25] = "RetiPodOptions",
    [0x27] = "GetAccessoryInfo",
    [0x28] = "RetAccessoryInfo",
    [0x29] = "GetiPodPreferences",
    [0x2A] = "RetiPodPreferences",
    [0x2B] = "SetiPodPreferences",
    [0x35] = "GetUIMode",
    [0x36] = "RetUIMode",
    [0x37] = "SetUIMode",
    [0x38] = "StartIDPS",
    [0x39] = "SetFIDTokenValues",
    [0x3A] = "RetFIDTokenValueACKs",
    [0x3B] = "EndIDPS",
    [0x3C] = "IDPSStatus",
    [0x3F] = "OpenDataSessionForProtocol",
    [0x40] = "CloseDataSession",
    [0x41] = "DevACK",
    [0x42] = "DevDataTransfer",
    [0x43] = "IPodDataTransfer",
    [0x46] = "SetAccStatusNotification",
    [0x47] = "RetAccStatusNotification",
    [0x48] = "AccessoryStatusNotification",
    [0x49] = "SetEventNotification",
    [0x4A] = "IPodNotification",
    [0x4B] = "GetiPodOptionsForLingo",
    [0x4C] = "RetiPodOptionsForLingo",
    [0x4D] = "GetEventNotification",
    [0x4E] = "RetEventNotification",
    [0x4F] = "GetSupportedEventNotification",
    [0x50] = "CancelCommand",
    [0x51] = "RetSupportedEventNotification",
    [0x54] = "SetAvailableCurrent",
    [0x64] = "RequestApplicationLaunch",
    [0x65] = "GetNowPlayingFocusApp",
    [0x66] = "RetNowPlayingFocusApp",
};

const char *iap_general_cmd_name(uint8_t cmd) {
    if (cmd < sizeof(general_names) / sizeof(general_names[0]) && general_names[cmd])
        return general_names[cmd];
    return "?";
}

// Fixed size of radio request data (without transaction number); -1 — variable.
// As in ipod Lookup(), we decide by it whether the packet contains a transaction number.
static int general_fixed_size(uint8_t cmd) {
    switch (cmd) {
        case 0x00: case 0x03: case 0x05: case 0x06: case 0x07: case 0x09: case 0x0B:
        case 0x0D: case 0x11: case 0x1A: case 0x24: case 0x35: case 0x38: case 0x4D:
        case 0x4F:
            return 0;
        case 0x0F: case 0x1C: case 0x1F: case 0x29: case 0x37: case 0x3B: case 0x4B:
            return 1;
        case 0x2B: return 3;
        case 0x50: return 5;
        case 0x49: return 8;
        case 0x13: return 12;
        case 0x1D: return 21;
        case 0x54: return 2;
        default: return -1;
    }
}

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
static void send_general(iap_ctx_t *ctx, uint8_t cmd, int32_t trx, const uint8_t *data, size_t dlen) {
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

static void ack(iap_ctx_t *ctx, int32_t trx, uint8_t status, uint8_t cmd) {
    uint8_t d[2] = {status, cmd};
    send_general(ctx, 0x02, trx, d, 2);
}

static void put_u64(uint8_t *p, uint64_t v) {
    for (int i = 7; i >= 0; i--) {
        p[i] = (uint8_t)v;
        v >>= 8;
    }
}

static void lingo_version(uint8_t lingo, uint8_t *maj, uint8_t *min) {
    *maj = 1;
    switch (lingo) {
        case 0x00: *min = 9; break;
        case 0x03: *min = 5; break;
        case 0x04: *min = 12; break;
        case 0x0A: *min = 2; break;
        default: *min = 1; break;
    }
}

// ---------------------------------------------------------------- General lingo

static void handle_general(iap_ctx_t *ctx, uint8_t cmd, const uint8_t *body, size_t blen) {
    // Transaction numbers: 0x00 and 0x13 commands turn off, 0x38 turns on (cmd.go handleCmdID).
    if (cmd == 0x00 || cmd == 0x13) ctx->trx_enabled = false;
    if (cmd == 0x38) ctx->trx_enabled = true;

    int fixed = general_fixed_size(cmd);
    bool has_trx;
    if (fixed >= 0 && blen == (size_t)fixed)
        has_trx = false;
    else if (fixed >= 0 && blen == (size_t)fixed + 2)
        has_trx = true;
    else
        has_trx = ctx->trx_enabled;
    if (has_trx && blen < 2) has_trx = false;

    int32_t req_trx = -1;
    const uint8_t *d = body;
    size_t dl = blen;
    if (has_trx) {
        req_trx = ((int32_t)body[0] << 8) | body[1];
        d += 2;
        dl -= 2;
    }
    // The answer carries the transaction number of the request, if there was one and transactions are enabled (ipod Respond).
    int32_t rt = (ctx->trx_enabled && req_trx >= 0) ? req_trx : -1;

    ctx->log("iap< 00:%02X %s trx=%s%ld len=%u", cmd, iap_general_cmd_name(cmd),
             req_trx < 0 ? "-" : "", req_trx < 0 ? 0L : (long)req_trx, (unsigned)dl);

    // Marks for parsing the G1 gate — written in any mode.
    if (cmd == 0x1A) ctx->log("MARK AUTH_IPOD_INFO_REQUESTED");
    if (cmd == 0x1D) ctx->log("MARK AUTH_IPOD_SIGNATURE_REQUESTED");
    if (cmd == 0x1F && dl >= 1) ctx->log("MARK AUTH_IPOD_STATUS=%02X", d[0]);
    if (cmd == 0x13 && dl >= 12) {
        uint32_t lingoes = ((uint32_t)d[0] << 24) | ((uint32_t)d[1] << 16) | ((uint32_t)d[2] << 8) | d[3];
        uint32_t opts = ((uint32_t)d[4] << 24) | ((uint32_t)d[5] << 16) | ((uint32_t)d[6] << 8) | d[7];
        uint32_t dev = ((uint32_t)d[8] << 24) | ((uint32_t)d[9] << 16) | ((uint32_t)d[10] << 8) | d[11];
        ctx->log("MARK IDENTIFY lingoes=%08lX options=%08lX device_id=%08lX", (unsigned long)lingoes,
                 (unsigned long)opts, (unsigned long)dev);
    }

    if (!ctx->respond) return;

    uint8_t out[64];
    switch (cmd) {
        case 0x03:  // RequestRemoteUIMode
            out[0] = ctx->ui_mode == 1 ? 1 : 0;
            send_general(ctx, 0x04, rt, out, 1);
            break;
        case 0x05:  // EnterRemoteUIMode
        case 0x06: {  // ExitRemoteUIMode
            uint8_t want = (cmd == 0x05) ? 1 : 0;
            if (ctx->ui_mode == want) {
                ack(ctx, rt, 0x00, cmd);
            } else {
                uint8_t p[6] = {0x06, cmd, 0, 0, 0x01, 0x2C};  // wait 300 ms
                send_general(ctx, 0x02, rt, p, 6);
                ctx->ui_mode = want;
                ack(ctx, rt, 0x00, cmd);
            }
            break;
        }
        case 0x07: {  // RequestiPodName
            static const char name[] = "ipod-gadget";
            send_general(ctx, 0x08, rt, (const uint8_t *)name, sizeof(name));  // with zero at the end
            break;
        }
        case 0x09:  // RequestiPodSoftwareVersion
            out[0] = 7; out[1] = 1; out[2] = 2;
            send_general(ctx, 0x0A, rt, out, 3);
            break;
        case 0x0B: {  // RequestiPodSerialNum
            static const char serial[] = "abcd1234";
            send_general(ctx, 0x0C, rt, (const uint8_t *)serial, sizeof(serial));
            break;
        }
        case 0x0D: {  // RequestiPodModelNum: iPhone 4
            uint8_t p[10] = {0x00, 0x11, 0x13, 0x49, 'M', 'C', '6', '7', '6', 0x00};
            send_general(ctx, 0x0E, rt, p, sizeof(p));
            break;
        }
        case 0x0F:  // RequestLingoProtocolVersion
            if (dl < 1) break;
            out[0] = d[0];
            lingo_version(d[0], &out[1], &out[2]);
            send_general(ctx, 0x10, rt, out, 3);
            break;
        case 0x11:  // RequestTransportMaxPayloadSize
            out[0] = 0xFF; out[1] = 0xFF;
            send_general(ctx, 0x12, rt, out, 2);
            break;
        case 0x13: {  // IdentifyDeviceLingoes
            ack(ctx, rt, 0x00, 0x13);
            uint32_t dev = 0;
            if (dl >= 12)
                dev = ((uint32_t)d[8] << 24) | ((uint32_t)d[9] << 16) | ((uint32_t)d[10] << 8) | d[11];
            if (dev != 0) send_general(ctx, 0x14, rt, NULL, 0);  // GetDevAuthenticationInfo
            break;
        }
        case 0x15:  // RetDevAuthenticationInfo
            if (dl < 2) break;
            if (d[0] >= 2) {
                if (dl < 4) break;
                uint8_t cur = d[2], max = d[3];
                ctx->log("MARK DEV_CERT section=%u/%u bytes=%u", cur, max, (unsigned)(dl - 4));
                if (cur < max) {
                    ack(ctx, rt, 0x00, 0x15);
                } else {
                    out[0] = 0x00;
                    send_general(ctx, 0x16, rt, out, 1);
                    uint8_t sig[21];
                    memset(sig, 0, sizeof(sig));  // call from zeros, counter 0 — as in ipod
                    send_general(ctx, 0x17, rt, sig, sizeof(sig));
                }
            } else {
                out[0] = 0x00;
                send_general(ctx, 0x16, rt, out, 1);
            }
            break;
        case 0x18:  // RetDevAuthenticationSignature: signature is not verified, "passed"
            out[0] = 0x00;
            send_general(ctx, 0x19, rt, out, 1);
            break;
        case 0x1A:
            // In the ipod, the RetiPodAuthenticationInfo response is not serialized (field-slice without MarshalBinary).
            // So nothing is actually sent. Repeat: we do not answer.
            ctx->log("MARK AUTH_IPOD_INFO_NOT_ANSWERED (as in ipod)");
            break;
        case 0x1D:  // GetiPodAuthenticationSignature: return the call itself (as ipod)
            if (dl < 20) break;
            send_general(ctx, 0x1E, rt, d, 20);
            break;
        case 0x24:  // GetiPodOptions
            put_u64(out, 0);
            send_general(ctx, 0x25, rt, out, 8);
            break;
        case 0x29:  // GetiPodPreferences
            if (dl < 1) break;
            out[0] = d[0];
            out[1] = 0;
            send_general(ctx, 0x2A, rt, out, 2);
            break;
        case 0x2B:  // SetiPodPreferences
        case 0x37:  // SetUIMode
        case 0x49:  // SetEventNotification
        case 0x50:  // CancelCommand
            ack(ctx, rt, 0x00, cmd);
            break;
        case 0x35:  // GetUIMode
            out[0] = ctx->ui_mode;
            send_general(ctx, 0x36, rt, out, 1);
            break;
        case 0x38:  // StartIDPS
            ctx->trx_counter = 0;
            ack(ctx, rt, 0x00, 0x38);
            break;
        case 0x39: {  // SetFIDTokenValues → RetFIDTokenValueACKs
            if (dl < 1) break;
            uint8_t resp[128];
            size_t rn = 0;
            uint8_t count = d[0];
            resp[rn++] = count;
            size_t p = 1;
            for (uint8_t i = 0; i < count; i++) {
                if (p >= dl) break;
                uint8_t tlen = d[p];
                const uint8_t *t = d + p + 1;
                if (p + 1 + tlen > dl || tlen < 2) break;
                uint8_t ty = t[0], st = t[1];
                uint8_t a[2];
                size_t an = 1;
                a[0] = 0x00;
                if (ty == 0x00 && (st == 0x02 || st == 0x03 || st == 0x04) && tlen >= 3) {
                    a[1] = t[2];  // AccInfoType / PrefClass / ProtocolIndex
                    an = 2;
                }
                if (!(ty == 0x01 || (ty == 0x00 && st <= 0x08 && st != 0x06))) {
                    // Difference: ipod does not answer an unknown token at all; we confirm 00.
                    ctx->log("MARK FID_TOKEN_UNKNOWN %02X:%02X", ty, st);
                }
                ctx->log("MARK FID_TOKEN %02X:%02X len=%u", ty, st, tlen);
                if (rn + 3 + an > sizeof(resp)) break;
                resp[rn++] = (uint8_t)(2 + an);
                resp[rn++] = ty;
                resp[rn++] = st;
                memcpy(resp + rn, a, an);
                rn += an;
                p += 1 + tlen;
            }
            send_general(ctx, 0x3A, rt, resp, rn);
            break;
        }
        case 0x3B:  // EndIDPS
            if (dl < 1) break;
            switch (d[0]) {
                case 0x00:
                    out[0] = 0x00;
                    send_general(ctx, 0x3C, rt, out, 1);
                    // ipod Send(): own command, transaction number from the counter
                    ctx->trx_counter++;
                    send_general(ctx, 0x14, ctx->trx_enabled ? (int32_t)ctx->trx_counter : -1, NULL, 0);
                    break;
                case 0x01:
                    out[0] = 0x04;
                    send_general(ctx, 0x3C, rt, out, 1);
                    break;
                case 0x02:
                    out[0] = 0x06;
                    send_general(ctx, 0x3C, rt, out, 1);
                    break;
                default:
                    break;
            }
            break;
        case 0x4B:  // GetiPodOptionsForLingo
            if (dl < 1) break;
            out[0] = d[0];
            put_u64(out + 1, d[0] == 0x00 ? 0x000000063DEF73FFull : 0);
            send_general(ctx, 0x4C, rt, out, 9);
            break;
        case 0x4D:  // GetEventNotification
            put_u64(out, 0);
            send_general(ctx, 0x4E, rt, out, 8);
            break;
        case 0x4F:  // GetSupportedEventNotification
            put_u64(out, 0);
            send_general(ctx, 0x51, rt, out, 8);
            break;
        default:
            // The rest (0x1C, 0x1F, 0x28, 0x48, 0x54 and unknown ones): log only.
            break;
    }
}

// ---------------------------------------------------------------- Receiving

static void handle_packet(iap_ctx_t *ctx, const uint8_t *p, size_t n) {
    ctx->packets_rx++;
    if (n < 2) {
        ctx->log("iap< short packet len=%u", (unsigned)n);
        return;
    }
    uint8_t lingo = p[0];
    if (ctx->hook && ctx->hook(p, n)) {
        if (lingo == 0x00)
            ctx->log("iap< 00:%02X %s len=%u (rule)", p[1], iap_general_cmd_name(p[1]), (unsigned)(n - 2));
        else
            ctx->log("iap< %02X:%02X len=%u (rule)", lingo, p[1], (unsigned)(n - 2));
        return;
    }
    if (ctx->respond && ctx->ext && ctx->ext(ctx, p, n)) {
        if (lingo == 0x00)
            ctx->log("iap< 00:%02X %s len=%u", p[1], iap_general_cmd_name(p[1]), (unsigned)(n - 2));
        else if (n >= 3)
            ctx->log("iap< %02X:%02X%02X len=%u", lingo, p[1], p[2], (unsigned)(n - 3));
        return;
    }
    if (lingo == 0x00) {
        handle_general(ctx, p[1], p + 2, n - 2);
        return;
    }
    // Other command groups are only recorded for now (Extended Remote: command number 2 bytes).
    if (lingo == 0x04 && n >= 3) {
        ctx->log("iap< %02X:%02X%02X len=%u (not handled)", lingo, p[1], p[2], (unsigned)(n - 3));
    } else {
        ctx->log("iap< %02X:%02X len=%u (not handled)", lingo, p[1], (unsigned)(n - 2));
    }
}

static void process_frame(iap_ctx_t *ctx) {
    const uint8_t *buf = ctx->frame;
    size_t len = ctx->frame_len;
    while (len > 0) {
        const uint8_t *payload;
        size_t plen, used;
        int r = iap_parse_packet(buf, len, &payload, &plen, &used);
        if (r == 0) break;
        if (r < 0) {
            ctx->packets_bad++;
            ctx->log("iap< bad packet (short or checksum)");
            break;  // as in ipod: after an error, frame parsing stops
        }
        handle_packet(ctx, payload, plen);
        buf += used;
        len -= used;
    }
}

void iap_on_report(iap_ctx_t *ctx, const uint8_t *data, uint16_t len) {
    if (len < 2) return;
    uint8_t lc = data[1];
    const uint8_t *pl = data + 2;
    uint16_t pn = (uint16_t)(len - 2);

    switch (lc) {
        case 0x00:  // frame in one report
        case 0x02:  // first part
            ctx->frame_len = 0;
            ctx->frame_overflow = false;
            break;
        case 0x01:  // last part
        case 0x03:  // middle part
            break;
        default:
            ctx->log("iap< unknown link control %02X", lc);
            return;
    }
    if (ctx->frame_len + pn > IAP_FRAME_MAX) {
        ctx->frame_overflow = true;
        pn = (uint16_t)(IAP_FRAME_MAX - ctx->frame_len);
    }
    memcpy(ctx->frame + ctx->frame_len, pl, pn);
    ctx->frame_len = (uint16_t)(ctx->frame_len + pn);

    if (lc == 0x00 || lc == 0x01) {
        if (ctx->frame_overflow) ctx->log("iap< frame overflow (> %u bytes)", IAP_FRAME_MAX);
        process_frame(ctx);
        ctx->frame_len = 0;
    }
}

void iap_on_serial(iap_ctx_t *ctx, const uint8_t *data, uint16_t len) {
    for (uint16_t i = 0; i < len; i++) {
        if (ctx->frame_len >= IAP_FRAME_MAX) {
            ctx->log("iap< serial buffer overflow, %u bytes dropped", (unsigned)ctx->frame_len);
            ctx->frame_len = 0;
        }
        ctx->frame[ctx->frame_len++] = data[i];
    }
    for (;;) {
        // skip everything up to 0x55 (including the sync byte 0xFF)
        uint16_t skip = 0;
        while (skip < ctx->frame_len && ctx->frame[skip] != 0x55) skip++;
        if (skip) {
            for (uint16_t k = 0; k < skip; k++)
                if (ctx->frame[k] != 0xFF) {
                    ctx->log("iap< serial: %u byte(s) before 0x55 skipped", (unsigned)skip);
                    break;
                }
            memmove(ctx->frame, ctx->frame + skip, ctx->frame_len - skip);
            ctx->frame_len = (uint16_t)(ctx->frame_len - skip);
        }
        if (ctx->frame_len < 2) return;
        size_t hdr, n;
        if (ctx->frame[1] == 0x00) {
            if (ctx->frame_len < 4) return;
            n = ((size_t)ctx->frame[2] << 8) | ctx->frame[3];
            hdr = 4;
        } else {
            n = ctx->frame[1];
            hdr = 2;
        }
        size_t total = hdr + n + 1;
        if (total > IAP_FRAME_MAX) {  // garbage instead of length — skip a byte
            memmove(ctx->frame, ctx->frame + 1, ctx->frame_len - 1);
            ctx->frame_len--;
            continue;
        }
        if (ctx->frame_len < total) return;
        uint8_t sum = 0;
        for (size_t k = 1; k < total; k++) sum = (uint8_t)(sum + ctx->frame[k]);
        if (sum != 0) {
            ctx->packets_bad++;
            ctx->log("iap< serial: bad checksum, resync");
            memmove(ctx->frame, ctx->frame + 1, ctx->frame_len - 1);
            ctx->frame_len--;
            continue;
        }
        handle_packet(ctx, ctx->frame + hdr, n);
        memmove(ctx->frame, ctx->frame + total, ctx->frame_len - total);
        ctx->frame_len = (uint16_t)(ctx->frame_len - total);
    }
}

void iap_reset(iap_ctx_t *ctx) {
    ctx->frame_len = 0;
    ctx->frame_overflow = false;
    ctx->trx_enabled = false;
    ctx->trx_counter = 0;
    ctx->ui_mode = 0;
}

void iap_init(iap_ctx_t *ctx, bool respond, iap_send_report_fn send, iap_log_fn log) {
    memset(ctx, 0, sizeof(*ctx));
    ctx->respond = respond;
    ctx->send = send;
    ctx->log = log;
}
