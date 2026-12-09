// Probe log (log.c) on the host (IPICO-166): the ring buffer, the output filter by log level, the recorder fed before the
// filter, the collapse of repeated iap lines (not at level 2), the level header and the replay marker at a BLE subscription,
// the slicing of BLE reads, a lagging BLE client, quiet mode, injected bytes, trace lines, long lines, UART back pressure
// and overflow. The hardware is in tests/stubs (UART, GPIO, clock, interrupts); no firmware file is changed.
// cc -std=c11 -Wall -Wextra -I firmware/probe -I firmware/probe/tests/stubs firmware/probe/log.c firmware/probe/loglevel.c \
//    firmware/probe/logline.c firmware/probe/tests/test_log.c -o /tmp/test_log
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "log.h"
#include "loglevel.h"

// ---- the fake hardware (the stubs declare these)
bool fake_uart_writable = true;
unsigned fake_uart_rx_n;
uint8_t fake_uart_rx[64];
uint64_t fake_now_us = 1234567;
unsigned fake_irq_off;

static char sent[200000];
static size_t sent_n;
void fake_uart_sent(uint8_t c) {
    if (sent_n < sizeof sent) sent[sent_n++] = (char)c;
}

// the recorder (rec.c is not linked): count the calls and the bytes, keep the text of the last call
static unsigned rec_calls;
static size_t rec_bytes;
void rec_text(const char *s, uint32_t n) {
    rec_calls++;
    rec_bytes += n;
    (void)s;
}

static int failures;
#define CHECK(c, ...)                              \
    do {                                           \
        if (!(c)) {                                \
            failures++;                            \
            printf("FAIL %d: ", __LINE__);         \
            printf(__VA_ARGS__);                   \
            printf("\n");                          \
        }                                          \
    } while (0)

#define STAMP "   1234567 "  // %10llu of 1234567 plus a space: 11 bytes

// log.c keeps its ring, repeat state, BLE state and injection buffer in statics that log_init does not clear.
// Reset them through the public calls: hand the leftovers to the fake UART, close a pending iap run, drop the BLE
// client and the injected bytes, then clear what the fake UART collected.
static void reset_all(void) {
    fake_uart_writable = true;
    fake_uart_rx_n = 0;
    loglevel_set(2);                 // the count line of a pending iap run is printed at any level here
    log_line("reset");               // a non-iap line closes the pending iap run (flush_repeats)
    log_flush();                     // drains the ring into the fake UART
    log_ble_attach(false);
    while (log_getc() != -1) {}      // empty the injection buffer
    sent_n = 0;
    memset(sent, 0, sizeof sent);
    rec_calls = 0;
    rec_bytes = 0;
    loglevel_set(0);
    log_set_quiet(false);
    log_init();
}

// Drain the UART side and return what was sent (the buffer is owned by the test helper).
static const char *drain(void) {
    log_flush();
    sent[sent_n] = 0;
    return sent;
}

static bool sent_has(const char *s) { return strstr(sent, s) != NULL; }

// ---------------------------------------------------------------- output and the filter

static void test_line_format_and_flush(void) {
    reset_all();
    log_line("CMD ok test=1");
    CHECK(strcmp(drain(), STAMP "CMD ok test=1\r\n") == 0, "a reply: stamp, text, CR LF, got \"%s\"", sent);
}

static void test_output_filter_and_recorder_before_it(void) {
    reset_all();
    loglevel_set(0);
    log_line("MARK BT AMS 2/2 \"x\"");          // level 1: not shown at 0, but recorded (the recorder takes level 1)
    CHECK(rec_calls == 1, "level-1 event goes to the recorder at level 0, calls %u", rec_calls);
    CHECK(strlen(drain()) == 0, "level-1 event is not shown at level 0");
    reset_all();
    loglevel_set(0);
    log_line("STAT ring: level=5");              // level 2: neither shown nor recorded
    CHECK(rec_calls == 0, "level-2 line is not recorded");
    CHECK(strlen(drain()) == 0, "level-2 line is not shown at level 0");
    reset_all();
    loglevel_set(1);
    log_line("MARK BT AMS 2/2 \"x\"");
    CHECK(sent_has(STAMP "MARK BT AMS 2/2 \"x\"\r\n") == false, "nothing sent before the flush");
    CHECK(strcmp(drain(), STAMP "MARK BT AMS 2/2 \"x\"\r\n") == 0, "level 1 shows the event");
    reset_all();
    loglevel_set(1);
    log_line("STAT ring: level=5");
    CHECK(strlen(drain()) == 0, "level 1 does not show own lines (level 2)");
}

static void test_faults_at_level_0(void) {
    reset_all();
    loglevel_set(0);
    log_line("MARK WATCHDOG reset");
    log_line("ERROR AAC decoder: bad frame");
    CHECK(strcmp(drain(), STAMP "MARK WATCHDOG reset\r\n" STAMP "ERROR AAC decoder: bad frame\r\n") == 0,
          "faults are shown at level 0, got \"%s\"", sent);
}

// ---------------------------------------------------------------- collapse of repeated iap lines

static const char *IAP = "iap< 00:03 RequestRemoteUIMode len=0";

static void test_collapse_at_level_1(void) {
    reset_all();
    loglevel_set(1);
    for (int i = 0; i < 5; i++) log_line("%s", IAP);
    log_line("CMD ok x");
    const char *want = STAMP "iap< 00:03 RequestRemoteUIMode len=0\r\n" STAMP "iap: the line above repeated 4 more times\r\n"
                             STAMP "CMD ok x\r\n";
    CHECK(strcmp(drain(), want) == 0, "five identical iap lines collapse into one with a count, got \"%s\"", sent);
}

static void test_no_collapse_at_level_2(void) {
    reset_all();
    loglevel_set(2);
    for (int i = 0; i < 5; i++) log_line("%s", IAP);
    log_line("CMD ok x");
    drain();
    size_t n_iap = 0;
    for (const char *p = sent; (p = strstr(p, "iap< 00:03")) != NULL; p++) n_iap++;
    CHECK(n_iap == 5, "level 2: every identical iap line is printed, got %lu", (unsigned long)n_iap);
    CHECK(!sent_has("repeated"), "level 2: no count line");
}

static void test_collapse_hidden_at_level_0(void) {
    reset_all();
    loglevel_set(0);
    for (int i = 0; i < 5; i++) log_line("%s", IAP);
    log_line("CMD ok x");
    CHECK(strcmp(drain(), STAMP "CMD ok x\r\n") == 0, "level 0: no iap lines and no count line, got \"%s\"", sent);
}

static void test_different_line_ends_the_run(void) {
    reset_all();
    loglevel_set(1);
    log_line("%s", IAP);
    log_line("%s", IAP);                          // collapsed
    log_line("iap< 00:0C ReturniPodSerialNum trx=-0 len=9");
    const char *want = STAMP "iap< 00:03 RequestRemoteUIMode len=0\r\n" STAMP "iap: the line above repeated 1 more times\r\n"
                             STAMP "iap< 00:0C ReturniPodSerialNum trx=-0 len=9\r\n";
    CHECK(strcmp(drain(), want) == 0, "a different iap line ends the run and gets its own line, got \"%s\"", sent);
}

// ---------------------------------------------------------------- the BLE client: header, marker, slicing, lag

static const char *HEADER = "LOGLEVEL 0 (car)\r\n---- replay of the last 4 KB follows ----\r\n";

// Read everything the BLE client would get, in reads of at most chunk bytes. Returns the total; dst keeps the first cap bytes.
static size_t ble_collect(uint8_t *dst, size_t cap, uint16_t chunk) {
    static uint8_t piece[1024];   // the largest chunk used is 300
    size_t g = 0;
    while (log_ble_pending()) {
        uint16_t k = log_ble_read(piece, chunk);
        if (k > chunk) return (size_t)-1;   // a read larger than the caller's buffer: reported by the caller
        for (uint16_t i = 0; i < k; i++) {
            if (g + i < cap) dst[g + i] = piece[i];
        }
        g += k;
    }
    return g;
}

static bool contains(const uint8_t *buf, size_t n, const char *s) {
    size_t m = strlen(s);
    for (size_t i = 0; i + m <= n; i++) {
        if (memcmp(buf + i, s, m) == 0) return true;
    }
    return false;
}

static void test_ble_header_and_replay_marker(void) {
    reset_all();
    loglevel_set(0);
    log_line("CMD ok a");                         // the newest line before the client subscribes
    log_ble_attach(true);
    CHECK(log_ble_pending(), "a subscribed client has data pending");
    static uint8_t got[8192];
    size_t g = ble_collect(got, sizeof got, 100);
    CHECK(g < sizeof got, "the replay fits the test buffer (got %lu bytes)", (unsigned long)g);
    CHECK(memcmp(got, HEADER, strlen(HEADER)) == 0, "the header comes first: LOGLEVEL and the replay marker");
    const char *last = STAMP "CMD ok a\r\n";
    size_t ll = strlen(last);
    CHECK(g >= ll && memcmp(got + g - ll, last, ll) == 0, "the replay ends with the newest line before the subscription");
    CHECK(!log_ble_pending(), "nothing pending after the read");
}

static void test_ble_replay_is_the_last_4_kb(void) {
    reset_all();
    loglevel_set(0);
    for (int i = 0; i < 400; i++) log_line("CMD ok filler %04d", i);   // about 12 KB of history
    log_ble_attach(true);
    size_t total = ble_collect(NULL, 0, 300);
    CHECK(total == strlen(HEADER) + 4096, "the replay is the header plus the last 4096 bytes, got %lu",
          (unsigned long)total);
}

static void test_ble_reads_are_sliced(void) {
    reset_all();
    loglevel_set(0);
    for (int i = 0; i < 20; i++) log_line("CMD ok slice %d", i);
    static uint8_t all[8192], small[8192];
    log_ble_attach(true);
    size_t n_all = ble_collect(all, sizeof all, 256);
    log_ble_attach(true);                         // same history again: a new replay of the same bytes
    size_t n_small = ble_collect(small, sizeof small, 5);
    CHECK(n_small != (size_t)-1, "no read returns more than the caller asked for (5 bytes)");
    CHECK(n_all == n_small && n_all < sizeof all, "5-byte reads give as many bytes as 256-byte reads, got %lu and %lu",
          (unsigned long)n_small, (unsigned long)n_all);
    CHECK(n_all == n_small && memcmp(all, small, n_all) == 0, "5-byte reads give the same bytes in the same order");
}

static void test_ble_lagging_client_gets_the_newest_window(void) {
    reset_all();
    loglevel_set(0);
    log_ble_attach(true);
    // more than the 16 KB window while the BLE client reads nothing; the UART is kept empty, so the ring does not drop
    for (int i = 0; i < 1000; i++) {
        log_line("CMD ok lag %04d", i);
        log_flush();
    }
    static uint8_t got[40000];
    size_t g = ble_collect(got, sizeof got, 300);
    CHECK(g == 16384 + strlen(HEADER), "a lagging client gets the newest 16 KB window plus the header, got %lu",
          (unsigned long)g);
    CHECK(contains(got, g, "CMD ok lag 0999") , "the newest line is in the window");
    CHECK(!contains(got, g, "CMD ok lag 0000"), "the oldest lines are skipped");
}

// ---------------------------------------------------------------- quiet mode, injected bytes, trace, long lines

static void test_quiet_suppresses_raw_output_only(void) {
    reset_all();
    log_set_quiet(true);
    CHECK(log_raw_printf("raw %d", 1) == 0, "quiet: raw output is not written");
    log_line("CMD ok while quiet");
    CHECK(strcmp(drain(), STAMP "CMD ok while quiet\r\n") == 0, "quiet does not affect the own lines");
    reset_all();
    CHECK(log_raw_printf("y") == 1, "not quiet: raw output is written");
    CHECK(strcmp(drain(), "y") == 0, "raw output has no stamp and no line break, got \"%s\"", sent);
}

static void test_injected_bytes_are_read_first(void) {
    reset_all();
    fake_uart_rx[0] = 'c';
    fake_uart_rx_n = 1;
    const uint8_t in[] = {'a', 'b'};
    log_inject(in, 2);
    CHECK(log_getc() == 'a', "injected byte 1 first");
    CHECK(log_getc() == 'b', "injected byte 2 second");
    CHECK(log_getc() == 'c', "then the UART byte");
    CHECK(log_getc() == -1, "then nothing (-1)");
}

static void test_inject_overflow_discards_the_excess(void) {
    reset_all();
    uint8_t big[300];
    memset(big, 'x', sizeof big);
    log_inject(big, sizeof big);
    int n = 0;
    while (log_getc() == 'x') n++;
    CHECK(n == 256, "the injection buffer keeps 256 bytes, got %d", n);
}

static void test_trace_only_at_level_2(void) {
    reset_all();
    const uint8_t d[] = {0x01, 0x0A, 0xFF};
    loglevel_set(1);
    log_trace('{', d, 3);
    CHECK(strlen(drain()) == 0, "byte dumps are not shown at level 1");
    reset_all();
    loglevel_set(2);
    log_trace('{', d, 3);
    CHECK(strcmp(drain(), STAMP "{ 01 0A FF\r\n") == 0, "level 2 dump: stamp, direction, hex bytes, got \"%s\"", sent);
}

static void test_long_line_is_cut_to_the_buffer(void) {
    reset_all();
    loglevel_set(0);
    // an ERROR line is a fault, shown at level 0 (the message itself is not classified by its words)
    char msg[321];
    memcpy(msg, "ERROR ", 6);
    memset(msg + 6, 'z', 300);
    msg[306] = 0;
    log_line("%s", msg);
    drain();
    CHECK(sent_n == 255, "a 300-byte message is cut to a 255-byte line with CR LF, got %lu", (unsigned long)sent_n);
    CHECK(sent_n >= 2 && sent[sent_n - 2] == '\r' && sent[sent_n - 1] == '\n', "the cut line ends with CR LF");
}

// ---------------------------------------------------------------- UART back pressure and overflow

static void test_uart_back_pressure(void) {
    reset_all();
    loglevel_set(0);
    log_line("CMD ok p");
    fake_uart_writable = false;
    CHECK(strlen(drain()) == 0, "UART not writable: nothing sent yet");
    fake_uart_writable = true;
    CHECK(strcmp(drain(), STAMP "CMD ok p\r\n") == 0, "when writable again the line is sent");
}

static void test_overflow_is_counted_and_reported(void) {
    reset_all();
    loglevel_set(0);
    uint32_t before = log_dropped();
    for (int i = 0; i < 1000; i++) log_line("CMD ok filler %04d", i);   // about 30 KB into a 16 KB ring, nothing flushed
    CHECK(log_dropped() > before, "the ring overflowed and the lost bytes are counted");
    for (int i = 0; i < 3; i++) log_flush();   // the report may need a second pass: it is written only when there is room
    sent[sent_n] = 0;
    CHECK(sent_has("LOG OVERFLOW dropped_total="), "the overflow is reported once the ring has room");
}

int main(void) {
    test_line_format_and_flush();
    test_output_filter_and_recorder_before_it();
    test_faults_at_level_0();
    test_collapse_at_level_1();
    test_no_collapse_at_level_2();
    test_collapse_hidden_at_level_0();
    test_different_line_ends_the_run();
    test_ble_header_and_replay_marker();
    test_ble_replay_is_the_last_4_kb();
    test_ble_reads_are_sliced();
    test_ble_lagging_client_gets_the_newest_window();
    test_quiet_suppresses_raw_output_only();
    test_injected_bytes_are_read_first();
    test_inject_overflow_discards_the_excess();
    test_trace_only_at_level_2();
    test_long_line_is_cut_to_the_buffer();
    test_uart_back_pressure();
    test_overflow_is_counted_and_reported();
    if (!failures) printf("OK: all log tests passed\n");
    return failures ? 1 : 0;
}
