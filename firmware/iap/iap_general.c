// General lingo (0x00): command names and replies. The values and the logic come from the ipod program, see iap.c.
#include "iap_internal.h"

#include <string.h>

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

void handle_general(iap_ctx_t *ctx, uint8_t cmd, const uint8_t *body, size_t blen) {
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
