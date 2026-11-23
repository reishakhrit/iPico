// Tests of rules.c, bootcfg.c and rule combinations with iap.c on Mac:
// cc -std=c11 -Wall -Wextra -Wpedantic -I firmware/probe firmware/probe/rules.c firmware/probe/bootcfg.c \
//    firmware/probe/iap.c firmware/probe/tests/test_rules.c -o /tmp/test_rules && /tmp/test_rules
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "bootcfg.h"
#include "iap.h"
#include "rules.h"

static int failures;
#define CHECK(cond, ...)                                \
    do {                                                \
        if (!(cond)) {                                  \
            failures++;                                 \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while (0)

// Fake clock and capture of what was sent
static uint64_t now_us;
static uint64_t fake_clock(void) { return now_us; }

static uint8_t sent[32][128];
static uint16_t sent_len[32];
static int nsent;
static void cap(const uint8_t *d, uint16_t n) {
    if (nsent < 32) {
        memcpy(sent[nsent], d, n);
        sent_len[nsent] = n;
    }
    nsent++;
}
static void reset_cap(void) { nsent = 0; }
static void quiet_log(const char *fmt, ...) { (void)fmt; }

static int add(const char *t) {
    char err[96] = "";
    int r = rules_add(t, err, sizeof(err));
    return r;
}

static void test_parse(void) {
    rules_init(fake_clock);
    char err[96];
    CHECK(add("00 13 => 00 02 00 13") == 0, "simple rule");
    CHECK(add("0013=>0002 0013|00 27 00 delay 20 once +std") == 1, "in one piece, all parameters");
    CHECK(add("00 07 =>") == 2, "rule without packets (silence)");
    CHECK(rules_count() == 3, "count=%d", rules_count());
    // errors
    CHECK(rules_add("00 13 00 02", err, sizeof(err)) < 0 && strstr(err, "=>"), "no arrow: %s", err);
    CHECK(rules_add("=> 00 02", err, sizeof(err)) < 0, "empty prefix");
    CHECK(rules_add("0 => 00 02", err, sizeof(err)) < 0, "odd-length hex in prefix");
    CHECK(rules_add("00 13 => 0Z", err, sizeof(err)) < 0, "not hex in the packet");
    CHECK(rules_add("00 13 => 00", err, sizeof(err)) < 0 && strstr(err, "2 bytes"), "packet of 1 byte: %s", err);
    CHECK(rules_add("00 13 => 00 02 || 00 03", err, sizeof(err)) < 0, "empty packet between |");
    CHECK(rules_add("00 13 => 00 02 delay", err, sizeof(err)) < 0, "delay without a number");
    CHECK(rules_add("00 13 => 00 02 delay 70000", err, sizeof(err)) < 0, "delay more than 60000");
    CHECK(rules_add("00 13 => 00 02 once foo", err, sizeof(err)) < 0, "garbage after parameters");
    CHECK(rules_add("00 13 => 00 02 | 00 03 | 00 04 | 00 05 | 00 06", err, sizeof(err)) < 0, "more than 4 packets");
    char longp[200];
    strcpy(longp, "00 => ");
    for (int i = 0; i < 65; i++) strcat(longp, "AA");
    CHECK(rules_add(longp, err, sizeof(err)) < 0, "packet longer than 64 bytes");
    char longtext[200];
    memset(longtext, 'A', 180);
    longtext[180] = 0;
    CHECK(rules_add(longtext, err, sizeof(err)) < 0, "line longer than 160");
    CHECK(rules_count() == 3, "errors did not add rules");
    // The word delay inside hex is not confused: "de1a" is not a word.
    CHECK(add("00 14 => de 1a") == 3, "hex that looks like a word");
    // table overflow
    rules_clear();
    for (int i = 0; i < RULES_MAX; i++) CHECK(add("00 01 => 00 02") == i, "fill level %d", i);
    CHECK(rules_add("00 01 => 00 02", err, sizeof(err)) < 0, "17th rule");
    // removal
    CHECK(rules_del(0) && rules_count() == RULES_MAX - 1, "del");
    CHECK(!rules_del(99) && !rules_del(-1), "del out-of-range");
    char out[256];
    CHECK(rules_format(0, out, sizeof(out)) && strstr(out, "00 01 => 00 02"), "format: %s", out);
    CHECK(!rules_format(50, out, sizeof(out)), "format out of range");
}

static void test_match_and_send(void) {
    rules_init(fake_clock);
    now_us = 1000000;
    add("00 13 => 00 02 00 13 | 00 27 00 delay 20");
    add("00 13 00 00 => 00 02 01 13");  // covered first (order matters)
    add("04 00 => 04 00 01 once");
    const uint8_t ident[] = {0x00, 0x13, 0x00, 0x00, 0x00, 0x01};
    CHECK(rules_on_packet(ident, sizeof(ident)) == true, "match → suppress built-in");
    CHECK(rules_pending() == 2, "2 packets in the queue, %d", rules_pending());
    reset_cap();
    rules_task(cap);
    CHECK(nsent == 0, "not sent before the delay");
    now_us += 19999;
    rules_task(cap);
    CHECK(nsent == 0, "1 us before the deadline — not sent");
    now_us += 1;
    rules_task(cap);
    CHECK(nsent == 2 && sent_len[0] == 4 && sent[0][1] == 0x02 && sent[1][1] == 0x27, "both packets in order");
    CHECK(rules_pending() == 0, "queue is empty");
    // prefix longer than packet
    const uint8_t shortp[] = {0x00};
    CHECK(rules_on_packet(shortp, 1) == false, "The short packet does not match");
    // once
    const uint8_t ext[] = {0x04, 0x00, 0x12};
    CHECK(rules_on_packet(ext, 3) == true, "once: first time");
    CHECK(rules_on_packet(ext, 3) == false, "once: second time does not fire");
    // no match
    const uint8_t other[] = {0x00, 0x07};
    CHECK(rules_on_packet(other, 2) == false, "no match → built-in response");
    // +std
    rules_clear();
    add("00 07 => 00 08 41 00 +std");
    CHECK(rules_on_packet(other, 2) == false, "+std → do not suppress the built-in");
    CHECK(rules_pending() == 1, "+std still puts its own packet");
    // silence
    rules_clear();
    add("00 07 =>");
    CHECK(rules_on_packet(other, 2) == true && rules_pending() == 0, "empty rule: silence");
    // queue overflow does not crash
    rules_clear();
    add("00 01 => 00 02 | 00 03 | 00 04 | 00 05");
    const uint8_t p1[] = {0x00, 0x01};
    for (int i = 0; i < 10; i++) rules_on_packet(p1, 2);
    CHECK(rules_pending() == RULES_PENDING_MAX, "queue limited to: %d", rules_pending());
    reset_cap();
    rules_task(cap);
    CHECK(nsent == RULES_PENDING_MAX, "everything from the queue was sent");
    rules_task(NULL);  // no sender — nothing
}

// Rules attached to iap.c (as in firmware): serial transport.
static void test_iap_hook(void) {
    rules_init(fake_clock);
    static iap_ctx_t c;
    iap_init(&c, true, cap, quiet_log);
    c.serial = true;
    c.hook = rules_on_packet;
    const uint8_t ident[] = {0xFF, 0x55, 0x0E, 0x00, 0x13, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0xDE};
    // no rules — built-in ACK
    reset_cap();
    iap_on_serial(&c, ident, sizeof(ident));
    const uint8_t ack[] = {0xFF, 0x55, 0x04, 0x00, 0x02, 0x00, 0x13, 0xE7};
    CHECK(nsent == 1 && sent_len[0] == sizeof(ack) && !memcmp(sent[0], ack, sizeof(ack)), "built-in ACK");
    // the rule replaces the answer; sending via iap_send_payload (FF 55 frame ... CHK)
    add("00 13 => 00 02 04 13");
    reset_cap();
    iap_on_serial(&c, ident, sizeof(ident));
    CHECK(nsent == 0, "built-in suppressed");
    // rule sender in firmware — usbmode_send_payload → iap_send_payload
    rules_task(NULL);
    CHECK(rules_pending() == 1, "rule reply in queue");
    uint8_t p[RULES_PAYLOAD_MAX];
    (void)p;
    // imitation of sending a rule through the same context
    reset_cap();
    const uint8_t pay[] = {0x00, 0x02, 0x04, 0x13};
    iap_send_payload(&c, pay, sizeof(pay));
    CHECK(nsent == 1 && sent[0][0] == 0xFF && sent[0][1] == 0x55 && sent[0][2] == 0x04 && sent[0][5] == 0x04,
          "rule packet in the frame");
    uint8_t sum = 0;
    for (int i = 2; i < sent_len[0]; i++) sum = (uint8_t)(sum + sent[0][i]);
    CHECK(sum == 0, "rule packet checksum");
    // HID transport with the same hook: SET_REPORT from the radio
    static iap_ctx_t h;
    iap_init(&h, true, cap, quiet_log);
    h.hook = rules_on_packet;
    rules_clear();
    reset_cap();
    const uint8_t rep[] = {0x05, 0x00, 0x55, 0x02, 0x00, 0x07, 0xF7, 0x00, 0x00};  // RequestiPodName
    iap_on_report(&h, rep, sizeof(rep));
    CHECK(nsent == 1 && sent[0][0] == 0x03, "HID: built-in ReturniPodName (report 03)");
    add("00 07 =>");
    reset_cap();
    iap_on_report(&h, rep, sizeof(rep));
    CHECK(nsent == 0, "HID: silence rule suppresses the response");
}

static void test_bootcfg(void) {
    static bootcfg_t c, d;
    memset(&c, 0, sizeof(c));
    CHECK(bootcfg_add(&c, "mode pl2303"), "add 1");
    CHECK(bootcfg_add(&c, "rule 00 13 => 00 02 00 13 delay 20"), "add 2");
    CHECK(!bootcfg_add(&c, ""), "empty line");
    CHECK(!bootcfg_add(&c, "a\nb"), "newline inside");
    char longl[200];
    memset(longl, 'x', 170);
    longl[170] = 0;
    CHECK(!bootcfg_add(&c, longl), "long line");
    static uint8_t blk[BOOT_BLOCK_SIZE];
    memset(blk, 0xFF, sizeof(blk));
    size_t n = bootcfg_pack(&c, blk, sizeof(blk));
    CHECK(n > 12, "pack");
    CHECK(bootcfg_unpack(blk, sizeof(blk), &d) && d.n == 2 && !strcmp(d.line[1], c.line[1]), "unpack");
    // corruption
    blk[20] ^= 1;
    CHECK(!bootcfg_unpack(blk, sizeof(blk), &d) && d.n == 0, "broken data → no scenario");
    blk[20] ^= 1;
    blk[0] = 'X';
    CHECK(!bootcfg_unpack(blk, sizeof(blk), &d), "foreign signature");
    memset(blk, 0xFF, sizeof(blk));
    CHECK(!bootcfg_unpack(blk, sizeof(blk), &d), "clean flash");
    // fill to the limit
    memset(&c, 0, sizeof(c));
    for (int i = 0; i < BOOT_LINES_MAX; i++) {
        char t[BOOT_LINE_MAX + 1];
        memset(t, 'a' + i % 26, BOOT_LINE_MAX);
        t[BOOT_LINE_MAX] = 0;
        CHECK(bootcfg_add(&c, t), "line %d", i);
    }
    CHECK(!bootcfg_add(&c, "x"), "25th line");
    n = bootcfg_pack(&c, blk, sizeof(blk));
    CHECK(n > 0 && n <= BOOT_BLOCK_SIZE, "24 lines of 160 fit in a sector: %zu", n);
    CHECK(bootcfg_unpack(blk, sizeof(blk), &d) && d.n == BOOT_LINES_MAX, "and read back");
    CHECK(bootcfg_del(&c, 0) && c.n == BOOT_LINES_MAX - 1 && !bootcfg_del(&c, 99), "del");
    CHECK(bootcfg_pack(&c, blk, 10) == 0, "little room → 0");
    // CRC-32 on a known vector
    CHECK(bootcfg_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u, "crc32");
}

int main(void) {
    test_parse();
    test_match_and_send();
    test_iap_hook();
    test_bootcfg();
    if (!failures) printf("OK: all rules/bootcfg tests passed\n");
    return failures ? 1 : 0;
}
