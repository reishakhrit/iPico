// iAP1 over USB HID: joining reports, parsing packets, General lingo replies.
// Values and reply logic are taken from the ipod-gadget and ipod projects
// (Andrew Onyshchuk, licensed by MIT): https://github.com/oandrew/ipod
// The module does not depend on hardware: reports are passed through a callback, the log through a callback.
#ifndef IAP_H
#define IAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IAP_FRAME_MAX 1024  // assembled HID frame (as REPORT_LENGTH in ipod-gadget)
#define IAP_REPORT_MAX 768  // longest report: ID + 767 bytes (“HS” variant; in FS — ID + 63)

// Send one HID report to the radio (report[0] = report ID, length including ID).
typedef void (*iap_send_report_fn)(const uint8_t *report, uint16_t len);
// Write a line to the log (printf format, without a newline at the end).
typedef void (*iap_log_fn)(const char *fmt, ...);

typedef struct iap_ctx {
    bool respond;            // False - only to listen, no replies
    bool hid_hs;             // splitting by reports of variant “HS” (0x01–0x0C), otherwise FS (0x01–0x04)
    // Rules from the console (rules.c): called for each received packet before the built-in response;
    // true — no built-in response needed (the rule answered by itself).
    bool (*hook)(const uint8_t *payload, size_t len);
    // Built-in handler for MINI (ext/ext.c): after rules, before general answers; true - processed.
    bool (*ext)(struct iap_ctx *ctx, const uint8_t *payload, size_t len);
    bool serial;             // transport — serial port (Y-cable BMW): send receives raw bytes FF 55 …
    iap_send_report_fn send;
    iap_log_fn log;

    // frame assembly
    uint8_t frame[IAP_FRAME_MAX];
    uint16_t frame_len;
    bool frame_overflow;

    // state of iPod
    bool trx_enabled;        // transaction numbers (on 0x38, off 0x00/0x13)
    uint16_t trx_counter;    // for own (non-response) commands
    uint8_t ui_mode;         // 0 – standard, 1 – extended

    // counters for totals
    uint32_t packets_rx;
    uint32_t packets_bad;
    uint32_t packets_tx;
} iap_ctx_t;

void iap_init(iap_ctx_t *ctx, bool respond, iap_send_report_fn send, iap_log_fn log);

// Report received from the radio via SET_REPORT: data[0] = report ID, data[1] = link control.
void iap_on_report(iap_ctx_t *ctx, const uint8_t *data, uint16_t len);

// Serial iAP bytes (FF 55 LEN …) received from the radio; the stream is split into packets by itself.
void iap_on_serial(iap_ctx_t *ctx, const uint8_t *data, uint16_t len);

// Reset the state on USB disconnect / reconnect.
void iap_reset(iap_ctx_t *ctx);

// Send the radio General 0x00 RequestIdentify (a request to introduce itself), without a transaction number.
void iap_send_request_identify(iap_ctx_t *ctx);

// Send a 0x55 packet to the radio with an arbitrary payload (lingo, cmd, ...). For the console.
bool iap_send_payload(iap_ctx_t *ctx, const uint8_t *payload, size_t len);

// Auxiliary (used in tests)
uint8_t iap_checksum(const uint8_t *data, size_t len);
const char *iap_general_cmd_name(uint8_t cmd);

// Build packet 0x55 from a payload (lingo, cmd, ...). Returns the length, or 0 if there is not enough space.
size_t iap_build_packet(const uint8_t *payload, size_t len, uint8_t *out, size_t out_max);

// Find and check a packet in buf. Return: 1 — packet found (payload/plen filled),
// 0 — no more packets, -1 — error (short packet or wrong sum)
// *consumed — how many bytes of buf have been passed (to find the next packet).
int iap_parse_packet(const uint8_t *buf, size_t len, const uint8_t **payload, size_t *plen,
                     size_t *consumed);

#endif
