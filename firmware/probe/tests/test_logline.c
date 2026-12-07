// Log line assembly (logline.c, IPICO-161): the finished line with CR LF on a real 256-byte buffer, the way log.c builds
// it: a 11-byte time stamp ("%10llu "), then vsnprintf into the room left (cap - stamp - 2), then logline_finish.
// The bug fixed in 842d4eb was sizeof of a pointer (the line was cut to 1 byte): the tests pass the cap explicitly.
// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/logline.c firmware/probe/tests/test_logline.c -o /tmp/test_logline
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "logline.h"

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

#define CAP 256
#define STAMP 11  // "%10llu " is 11 bytes

// Builds a line the way log_line does: stamp, then the message into the room left, then logline_finish.
static size_t build(char *line, size_t cap, const char *msg, int *m_out) {
    snprintf(line, STAMP + 1, "%10llu ", 123456789ULL);  // a fixed stamp: 11 characters
    int m = snprintf(line + STAMP, cap - STAMP - 2, "%s", msg);  // returns the length it would have written
    if (m < 0) m = 0;
    if (m_out) *m_out = m;
    return logline_finish(line, cap, STAMP, (size_t)m);
}

static bool ends_crlf(const char *line, size_t len) {
    return len >= 2 && line[len - 2] == '\r' && line[len - 1] == '\n';
}

static void test_255_chars(void) {
    char line[CAP];
    char msg[256];
    memset(msg, 'a', 255);
    msg[255] = 0;
    int m = 0;
    size_t len = build(line, CAP, msg, &m);
    CHECK(m == 255, "vsnprintf would write 255, got %d", m);
    CHECK(len == 255, "255-character message: line length 255, got %lu", (unsigned long)len);
    CHECK(ends_crlf(line, len), "255-character message: the last two bytes are CR LF");
    CHECK(line[253] == '\r' && line[254] == '\n', "CR LF at 253 and 254");
    CHECK(memcmp(line, " 123456789 ", 11) == 0, "time stamp intact");
    CHECK(line[STAMP] == 'a' && line[STAMP + 241] == 'a', "text starts after the stamp and keeps its characters");
}

static void test_empty(void) {
    char line[CAP];
    int m = 0;
    size_t len = build(line, CAP, "", &m);
    CHECK(m == 0, "empty message: vsnprintf writes 0, got %d", m);
    CHECK(len == STAMP + 2, "empty message: stamp plus CR LF = 13, got %lu", (unsigned long)len);
    CHECK(ends_crlf(line, len), "empty message: CR LF at the end");
    CHECK(line[10] == ' ', "empty message: the stamp is intact");
}

static void test_exactly_room(void) {
    // room for text: cap - stamp - 2 = 243 bytes, including the NUL vsnprintf writes; the text can be 242 bytes
    char line[CAP];
    char msg[256];
    memset(msg, 'b', 242);
    msg[242] = 0;
    int m = 0;
    size_t len = build(line, CAP, msg, &m);
    CHECK(m == 242, "exactly the room: vsnprintf writes 242, got %d", m);
    CHECK(len == 255, "exactly the room: line length 255, got %lu", (unsigned long)len);
    CHECK(ends_crlf(line, len), "exactly the room: CR LF at the end");
    CHECK(line[STAMP + 241] == 'b' && line[STAMP + 242] == '\r', "exactly the room: the last text byte is kept");
}

static void test_longer_than_room(void) {
    char line[CAP];
    char msg[401];
    memset(msg, 'c', 400);
    msg[400] = 0;
    int m = 0;
    size_t len = build(line, CAP, msg, &m);
    CHECK(m == 400, "400-character message: vsnprintf would write 400, got %d", m);
    CHECK(len == 255, "400-character message: cut to cap - 1 = 255, got %lu", (unsigned long)len);
    CHECK(ends_crlf(line, len), "400-character message: CR LF at the end");
}

static void test_all_lengths_fit(void) {
    // every message length from 0 to 400: the line never exceeds cap - 1 and always ends with CR LF
    char line[CAP];
    char msg[401];
    for (int k = 0; k <= 400; k++) {
        memset(msg, 'd', (size_t)k);
        msg[k] = 0;
        int m = 0;
        size_t len = build(line, CAP, msg, &m);
        if (len > CAP - 1 || !ends_crlf(line, len)) {
            CHECK(0, "length %d: line %lu, CR LF %d", k, (unsigned long)len, (int)ends_crlf(line, len));
            break;
        }
    }
}

static void test_small_caps(void) {
    char line[16];
    CHECK(logline_finish(line, 0, 0, 5) == 0, "cap 0 returns 0");
    CHECK(logline_finish(line, 2, 0, 5) == 0, "cap 2 returns 0");
    memset(line, 'x', sizeof line);
    size_t len = logline_finish(line, 3, 0, 5);
    CHECK(len == 2 && line[0] == '\r' && line[1] == '\n', "cap 3: room for CR LF only, got %lu", (unsigned long)len);
    len = logline_finish(line, 16, 2, 4);
    CHECK(len == 8 && ends_crlf(line, len), "cap 16 with stamp 2 and text 4: length 8, got %lu", (unsigned long)len);
    len = logline_finish(line, 256, 2, 0);
    CHECK(len == 4 && ends_crlf(line, len), "empty text with a 2-byte stamp: length 4, got %lu", (unsigned long)len);
}

static void test_cap_is_the_argument(void) {
    // the cap comes from the argument: a 64-byte buffer gives at most 63, whatever sizeof says for a pointer
    char line[64];
    char msg[200];
    memset(msg, 'e', 199);
    msg[199] = 0;
    int m = 0;
    size_t len = build(line, 64, msg, &m);
    CHECK(len == 63, "cap 64: at most 63, got %lu", (unsigned long)len);
    CHECK(ends_crlf(line, len), "cap 64: CR LF at the end");
}

static void test_collapse_count_line(void) {
    // the count line of a collapsed iap line: stamp, text, CR LF
    char line[CAP];
    int m = 0;
    size_t len = build(line, CAP, "iap: the line above repeated 5 more times", &m);
    CHECK(len == STAMP + strlen("iap: the line above repeated 5 more times") + 2,
          "count line: stamp + text + CR LF, got %lu", (unsigned long)len);
    CHECK(ends_crlf(line, len), "count line: CR LF at the end");
}

int main(void) {
    test_255_chars();
    test_empty();
    test_exactly_room();
    test_longer_than_room();
    test_all_lengths_fit();
    test_small_caps();
    test_cap_is_the_argument();
    test_collapse_count_line();
    if (!failures) printf("OK: all logline tests passed\n");
    return failures ? 1 : 0;
}
