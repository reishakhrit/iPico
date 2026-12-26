// Tests of iap/ on Mac: cc -Wall -Wextra -I../iap ../iap/*.c test_iap.c -o test_iap && ./test_iap
// Checksum and packet vectors — from crc_test.go and packet_test.go of the ipod program;
// The expected answers are counted by hand per the handler.go rules.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "iap.h"

static int failures = 0;
#define CHECK(cond, ...)                                  \
    do {                                                  \
        if (!(cond)) {                                    \
            failures++;                                   \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);   \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

// Capture of sent reports and logs
static uint8_t sent[32][IAP_REPORT_MAX];
static uint16_t sent_len[32];
static int sent_n = 0;
static char logbuf[16384];

static void cap_send(const uint8_t *r, uint16_t len) {
    if (sent_n < 32) {
        memcpy(sent[sent_n], r, len);
        sent_len[sent_n] = len;
    }
    sent_n++;
}

static void cap_log(const char *fmt, ...) {
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    strncat(logbuf, line, sizeof(logbuf) - strlen(logbuf) - 2);
    strcat(logbuf, "\n");
}

static void reset_capture(void) {
    sent_n = 0;
    logbuf[0] = 0;
}

static int bytes_eq(const uint8_t *a, const uint8_t *b, size_t n) { return memcmp(a, b, n) == 0; }

// Report "Radio → iPod": ID, link control, data, zero padding to the report length.
static void radio_report(iap_ctx_t *ctx, uint8_t id, uint8_t lc, const uint8_t *d, size_t n) {
    static const uint8_t out_len[] = {[5] = 8, [6] = 10, [7] = 14, [8] = 20, [9] = 63};
    uint8_t r[IAP_REPORT_MAX];
    memset(r, 0, sizeof(r));
    r[0] = id;
    r[1] = lc;
    memcpy(r + 2, d, n);
    iap_on_report(ctx, r, (uint16_t)(1 + out_len[id]));
}

// --- tests

static void test_checksum(void) {
    const uint8_t a[] = {0xfe, 0x01};
    const uint8_t b[] = {0xff, 0xff, 0x02};
    const uint8_t c[] = {0x04, 0x00, 0x11, 0x00, 0x01};
    const uint8_t d[] = {0x0d, 0x00, 0x4c, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x06, 0x3d, 0xef, 0x73, 0xff};
    CHECK(iap_checksum(NULL, 0) == 0x00, "empty");
    CHECK(iap_checksum(a, 2) == 0x01, "simple overflow");
    CHECK(iap_checksum(b, 3) == 0x00, "overflow");
    CHECK(iap_checksum(c, 5) == 0xea, "random");
    CHECK(iap_checksum(d, sizeof(d)) == 0xff, "long");
}

static void test_packets(void) {
    uint8_t out[400];
    const uint8_t p1[] = {0x01, 0x02, 0xfd};
    const uint8_t e1[] = {0x55, 0x03, 0x01, 0x02, 0xfd, 0xfd};
    size_t n = iap_build_packet(p1, 3, out, sizeof(out));
    CHECK(n == sizeof(e1) && bytes_eq(out, e1, n), "build with-data");

    uint8_t big[257];
    big[0] = 0x01;
    big[1] = 0x02;
    memset(big + 2, 0xee, 255);
    n = iap_build_packet(big, sizeof(big), out, sizeof(out));
    CHECK(n == 1 + 3 + 257 + 1, "build large len %zu", n);
    CHECK(out[1] == 0x00 && out[2] == 0x01 && out[3] == 0x01 && out[n - 1] == 0xe9, "build large header/crc");

    const uint8_t *pl;
    size_t plen, used;
    CHECK(iap_parse_packet(e1, sizeof(e1), &pl, &plen, &used) == 1 && plen == 3 && bytes_eq(pl, p1, 3),
          "parse with-data");
    const uint8_t bad[] = {0x55, 0x03, 0x01, 0x02, 0xfd, 0x22};
    CHECK(iap_parse_packet(bad, sizeof(bad), &pl, &plen, &used) == -1, "parse bad-crc");
    const uint8_t nostart[] = {0xff, 0x03, 0x01, 0x02, 0xfd, 0xfd};
    CHECK(iap_parse_packet(nostart, sizeof(nostart), &pl, &plen, &used) == 0, "parse wrong-start-byte");
    const uint8_t no_data[] = {0x55, 0x02, 0x01, 0x02, 256 - 0x05};
    CHECK(iap_parse_packet(no_data, sizeof(no_data), &pl, &plen, &used) == 1 && plen == 2, "parse no-data");
    CHECK(iap_parse_packet(out, n, &pl, &plen, &used) == 1 && plen == 257, "parse large");
    out[n - 1] = 0x22;
    CHECK(iap_parse_packet(out, n, &pl, &plen, &used) == -1, "parse large bad crc");
}

static void test_request_name(void) {
    iap_ctx_t ctx;
    iap_init(&ctx, true, cap_send, cap_log);
    reset_capture();
    const uint8_t req[] = {0x55, 0x02, 0x00, 0x07, 0xF7};
    radio_report(&ctx, 0x05, 0x00, req, sizeof(req));
    // 00 08 "ipod-gadget\0": length 0x0E, checksum 0xA5; 18 bytes → report 0x03 (up to 19 bytes)
    const uint8_t exp[] = {0x03, 0x00, 0x55, 0x0E, 0x00, 0x08, 'i', 'p', 'o', 'd', '-', 'g', 'a',
                           'd',  'g',  'e',  't',  0x00, 0xA5, 0x00, 0x00};
    CHECK(sent_n == 1, "name: reports %d", sent_n);
    CHECK(sent_len[0] == 21 && bytes_eq(sent[0], exp, 21), "name: bytes");
}

static void test_start_idps_trx(void) {
    iap_ctx_t ctx;
    iap_init(&ctx, true, cap_send, cap_log);
    reset_capture();
    const uint8_t req[] = {0x55, 0x04, 0x00, 0x38, 0x00, 0x01, 0xC3};
    radio_report(&ctx, 0x05, 0x00, req, sizeof(req));
    // ACK with transaction number 0x0001: 00 02 00 01 00 38, checksum 0xBF; 9 bytes → report 0x01
    const uint8_t exp[] = {0x01, 0x00, 0x55, 0x06, 0x00, 0x02, 0x00, 0x01, 0x00, 0x38, 0xBF, 0x00, 0x00};
    CHECK(sent_n == 1 && sent_len[0] == 13 && bytes_eq(sent[0], exp, 13), "StartIDPS ack");
    CHECK(ctx.trx_enabled, "StartIDPS enables transactions");
}

static void test_identify(void) {
    iap_ctx_t ctx;
    iap_init(&ctx, true, cap_send, cap_log);
    reset_capture();
    // IdentifyDeviceLingoes: lingoes 0x0000001D, options 0, device id 0x00000200
    uint8_t pl[] = {0x00, 0x13, 0, 0, 0, 0x1D, 0, 0, 0, 0, 0, 0, 0x02, 0x00};
    uint8_t pkt[32];
    size_t n = iap_build_packet(pl, sizeof(pl), pkt, sizeof(pkt));
    radio_report(&ctx, 0x08, 0x00, pkt, n);
    const uint8_t exp_ack[] = {0x01, 0x00, 0x55, 0x04, 0x00, 0x02, 0x00, 0x13, 0xE7};
    const uint8_t exp_auth[] = {0x01, 0x00, 0x55, 0x02, 0x00, 0x14, 0xEA};
    CHECK(sent_n == 2, "identify: reports %d", sent_n);
    CHECK(bytes_eq(sent[0], exp_ack, sizeof(exp_ack)), "identify: ack");
    CHECK(bytes_eq(sent[1], exp_auth, sizeof(exp_auth)), "identify: GetDevAuthenticationInfo");
    CHECK(strstr(logbuf, "MARK IDENTIFY lingoes=0000001D options=00000000 device_id=00000200") != NULL,
          "identify: log");
}

static void test_multi_report_input(void) {
    iap_ctx_t ctx;
    iap_init(&ctx, true, cap_send, cap_log);
    reset_capture();
    // RetDevAuthenticationInfo v2, section 0 of 0, 60 bytes of certificate → packet of 69 bytes, 2 reports
    uint8_t pl[66] = {0x00, 0x15, 0x02, 0x00, 0x00, 0x00};
    memset(pl + 6, 0xAB, 60);
    uint8_t pkt[80];
    size_t n = iap_build_packet(pl, sizeof(pl), pkt, sizeof(pkt));
    CHECK(n == 69, "multi: packet len %zu", n);
    radio_report(&ctx, 0x09, 0x02, pkt, 62);
    CHECK(sent_n == 0, "multi: no reply before last part");
    radio_report(&ctx, 0x05, 0x01, pkt + 62, n - 62);
    CHECK(sent_n == 2, "multi: reports %d", sent_n);
    // 0x16 [00]: 55 03 00 16 00 E7
    const uint8_t exp16[] = {0x01, 0x00, 0x55, 0x03, 0x00, 0x16, 0x00, 0xE7};
    CHECK(bytes_eq(sent[0], exp16, sizeof(exp16)), "multi: AckDevAuthenticationInfo");
    // 0x17: 23 bytes of payload (00 17 + 21 zeros) → packet of 26 bytes → report 0x04
    CHECK(sent[1][0] == 0x04 && sent[1][2] == 0x55 && sent[1][3] == 23 && sent[1][5] == 0x17,
          "multi: GetDevAuthenticationSignature");
    CHECK(strstr(logbuf, "MARK DEV_CERT section=0/0 bytes=60") != NULL, "multi: log");
}

static void test_long_output_split(void) {
    iap_ctx_t ctx;
    iap_init(&ctx, true, cap_send, cap_log);
    reset_capture();
    // SetFIDTokenValues: 20 AccCaps tokens (00:01, 8 bytes) → reply 1 + 20*4 = 81 bytes of data
    uint8_t pl[2 + 1 + 20 * 11];
    size_t k = 0;
    pl[k++] = 0x00;
    pl[k++] = 0x39;
    pl[k++] = 20;
    for (int i = 0; i < 20; i++) {
        pl[k++] = 10;
        pl[k++] = 0x00;
        pl[k++] = 0x01;
        memset(pl + k, 0, 8);
        k += 8;
    }
    uint8_t pkt[300];
    size_t n = iap_build_packet(pl, k, pkt, sizeof(pkt));
    // On input this frame is long: split into reports of 62 bytes (ID 0x09)
    size_t off = 0;
    while (off < n) {
        size_t part = (n - off > 62) ? 62 : n - off;
        uint8_t lc = (off == 0) ? (part < n - off ? 0x02 : 0x00) : (off + part < n ? 0x03 : 0x01);
        radio_report(&ctx, 0x09, lc, pkt + off, part);
        off += part;
    }
    // reply: payload 2 + 81 = 83 → packet of 86 bytes → 62 (ID 4, lc 02) + 24 (ID 4, lc 01)
    CHECK(sent_n == 2, "split: reports %d", sent_n);
    CHECK(sent[0][0] == 0x04 && sent[0][1] == 0x02 && sent_len[0] == 64, "split: first part");
    CHECK(sent[1][0] == 0x04 && sent[1][1] == 0x01, "split: last part");
    uint8_t joined[200];
    memcpy(joined, sent[0] + 2, 62);
    memcpy(joined + 62, sent[1] + 2, 62);
    const uint8_t *rp;
    size_t rplen, used;
    CHECK(iap_parse_packet(joined, 124, &rp, &rplen, &used) == 1 && rplen == 83, "split: reassembled");
    CHECK(rp[0] == 0x00 && rp[1] == 0x3A && rp[2] == 20 && rp[3] == 3 && rp[4] == 0x00 && rp[5] == 0x01 &&
              rp[6] == 0x00,
          "split: RetFIDTokenValueACKs content");
}

static void test_auth_ipod_and_silent(void) {
    iap_ctx_t ctx;
    iap_init(&ctx, true, cap_send, cap_log);
    reset_capture();
    const uint8_t req[] = {0x55, 0x02, 0x00, 0x1A, 0xE4};
    radio_report(&ctx, 0x05, 0x00, req, sizeof(req));
    CHECK(sent_n == 0, "0x1A: no answer (as ipod)");
    CHECK(strstr(logbuf, "MARK AUTH_IPOD_INFO_REQUESTED") != NULL, "0x1A: marked");

    // 0x1D: reply is the same challenge
    uint8_t pl[2 + 21] = {0x00, 0x1D};
    for (int i = 0; i < 20; i++) pl[2 + i] = (uint8_t)(i + 1);
    pl[22] = 0x01;
    uint8_t pkt[32];
    size_t n = iap_build_packet(pl, sizeof(pl), pkt, sizeof(pkt));
    reset_capture();
    radio_report(&ctx, 0x09, 0x00, pkt, n);
    CHECK(sent_n == 1 && sent[0][5] == 0x1E && bytes_eq(sent[0] + 6, pl + 2, 20), "0x1D: echo challenge");

    iap_ctx_t quiet;
    iap_init(&quiet, false, cap_send, cap_log);
    reset_capture();
    const uint8_t name[] = {0x55, 0x02, 0x00, 0x07, 0xF7};
    radio_report(&quiet, 0x05, 0x00, name, sizeof(name));
    CHECK(sent_n == 0, "silent: no reports");
    CHECK(strstr(logbuf, "iap< 00:07 RequestiPodName") != NULL, "silent: logged");
}


// Serial iAP (Y-cable mode, the pl2303 USB mode): FF 55 ..., split arbitrarily.
static void test_serial(void) {
    static iap_ctx_t c;
    iap_init(&c, true, cap_send, cap_log);
    c.serial = true;
    reset_capture();
    // garbage, then RequestiPodName (FF 55 02 00 07 F7), split into pieces
    const uint8_t part1[] = {0x12, 0xFF, 0x55, 0x02};
    const uint8_t part2[] = {0x00, 0x07};
    const uint8_t part3[] = {0xF7};
    iap_on_serial(&c, part1, sizeof(part1));
    iap_on_serial(&c, part2, sizeof(part2));
    CHECK(sent_n == 0, "reply up to the end of the packet");
    iap_on_serial(&c, part3, sizeof(part3));
    const uint8_t want[] = {0xFF, 0x55, 0x0E, 0x00, 0x08, 'i', 'p', 'o', 'd', '-', 'g', 'a', 'd', 'g', 'e', 't', 0x00, 0xA5};
    CHECK(sent_n == 1 && sent_len[0] == sizeof(want) && bytes_eq(sent[0], want, sizeof(want)),
          "ReturniPodName by serial port: n=%d len=%u", sent_n, sent_n ? sent_len[0] : 0);
    CHECK(c.packets_rx == 1, "packets_rx=%u", (unsigned)c.packets_rx);

    // broken checksum, then two packets in a row in one chunk
    reset_capture();
    const uint8_t bad_then_two[] = {0xFF, 0x55, 0x02, 0x00, 0x07, 0x00,  // wrong checksum
                                    0xFF, 0x55, 0x02, 0x00, 0x07, 0xF7, 0xFF, 0x55, 0x02, 0x00, 0x09, 0xF5};
    iap_on_serial(&c, bad_then_two, sizeof(bad_then_two));
    CHECK(c.packets_bad == 1, "packets_bad=%u", (unsigned)c.packets_bad);
    CHECK(sent_n == 2, "after resync, two replies, n=%d", sent_n);
    CHECK(sent_n >= 2 && sent[1][0] == 0xFF && sent[1][1] == 0x55 && sent[1][4] == 0x0A, "Second response: 0x0A");

    // RequestIdentify in serial form
    reset_capture();
    iap_send_request_identify(&c);
    const uint8_t ri[] = {0xFF, 0x55, 0x02, 0x00, 0x00, 0xFE};
    CHECK(sent_n == 1 && sent_len[0] == sizeof(ri) && bytes_eq(sent[0], ri, sizeof(ri)), "RequestIdentify serial");
}

// IPICO-210: a frame to send that is longer than 767 bytes does not fit one serial write and is dropped; that must be seen
// in the log (the wording is free). A payload of n > 256 bytes makes a frame of n + 5 bytes.
static void test_serial_too_long(void) {
    static iap_ctx_t c;
    static uint8_t pay[800];
    memset(pay, 0x11, sizeof(pay));
    iap_init(&c, true, cap_send, cap_log);
    c.serial = true;

    reset_capture();
    iap_send_payload(&c, pay, 762);  // frame 767: the longest that is sent (768 with the sync byte)
    CHECK(sent_n == 1 && sent_len[0] == IAP_REPORT_MAX, "frame of 767: n=%d len=%u", sent_n, sent_n ? sent_len[0] : 0);
    CHECK(logbuf[0] == 0, "frame of 767: no log line, got: %s", logbuf);

    const size_t too_long[] = {763, 800};
    for (size_t i = 0; i < 2; i++) {
        reset_capture();
        iap_send_payload(&c, pay, too_long[i]);
        CHECK(sent_n == 0, "payload %u: nothing is sent, n=%d", (unsigned)too_long[i], sent_n);
        const char *nl = strchr(logbuf, '\n');
        CHECK(nl != NULL && nl[1] == 0, "payload %u: exactly one log line, got: \"%s\"", (unsigned)too_long[i], logbuf);
    }

    // over USB HID the same frame is split into reports: sent, no line
    c.serial = false;
    reset_capture();
    iap_send_payload(&c, pay, 800);
    CHECK(sent_n > 1 && logbuf[0] == 0, "HID: n=%d, log: %s", sent_n, logbuf);
}

int main(void) {
    test_checksum();
    test_packets();
    test_request_name();
    test_start_idps_trx();
    test_identify();
    test_multi_report_input();
    test_long_output_split();
    test_auth_ipod_and_silent();
    test_serial();
    test_serial_too_long();
    if (failures == 0) printf("OK: all iap tests passed\n");
    return failures ? 1 : 0;
}
