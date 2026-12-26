// iAP1 over USB HID for the radio probe.
// Values and logic of General lingo replies are carried over from the ipod program
// (Andrew Onyshchuk, MIT): https://github.com/oandrew/ipod
//   lingo-general/handler.go, lingo-general/general.go, cmd/ipod/general.go,
//   packet.go, crc.go, cmd.go, hid/hid.go, hid/report_def.go
// Differences from ipod are marked with the comment “Difference”.
#include "iap_internal.h"

#include <string.h>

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
