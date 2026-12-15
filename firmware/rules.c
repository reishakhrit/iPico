#include "rules.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char text[RULES_TEXT_MAX + 1];
    uint8_t prefix[RULES_PREFIX_MAX];
    uint8_t prefix_len;
    uint8_t out[RULES_OUT_MAX][RULES_PAYLOAD_MAX];
    uint8_t out_len[RULES_OUT_MAX];
    uint8_t out_n;
    uint32_t delay_ms;
    bool once;
    bool std;
    uint32_t hits;
} rule_t;

typedef struct {
    uint64_t due_us;
    uint8_t data[RULES_PAYLOAD_MAX];
    uint8_t len;
} pending_t;

static rule_t rules[RULES_MAX];
static int nrules;
static pending_t pend[RULES_PENDING_MAX];
static int npend;
static rules_clock_fn clock_fn;

void rules_init(rules_clock_fn clock) {
    clock_fn = clock;
    nrules = 0;
    npend = 0;
}

// Parse hex in [s, e): "55 02 00" or "550200". -1 — error or more than max bytes.
static int parse_hex_span(const char *s, const char *e, uint8_t *out, int max) {
    int n = 0, half = -1;
    for (; s < e; s++) {
        int c = (unsigned char)*s;
        if (isspace(c) || c == ',') continue;
        int v;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
        else return -1;
        if (half < 0) {
            half = v;
        } else {
            if (n >= max) return -1;
            out[n++] = (uint8_t)(half << 4 | v);
            half = -1;
        }
    }
    return half < 0 ? n : -1;
}

static void set_err(char *err, size_t errlen, const char *msg) {
    if (err && errlen) snprintf(err, errlen, "%s", msg);
}

// Find the parameter word (delay/once/+std) in the tail; return a pointer to its beginning or NULL.
static const char *find_word(const char *s, const char *e, const char *w) {
    size_t wl = strlen(w);
    for (const char *p = s; p + wl <= e; p++) {
        if (strncmp(p, w, wl) != 0) continue;
        bool left = p == s || isspace((unsigned char)p[-1]);
        bool right = p + wl == e || isspace((unsigned char)p[wl]);
        if (left && right) return p;
    }
    return NULL;
}

int rules_add(const char *text, char *err, size_t errlen) {
    if (nrules >= RULES_MAX) {
        set_err(err, errlen, "rules already 16 — remove extra ones (rule del / rule clear)");
        return -1;
    }
    if (strlen(text) > RULES_TEXT_MAX) {
        set_err(err, errlen, "too-long rule");
        return -1;
    }
    const char *arrow = strstr(text, "=>");
    if (!arrow) {
        set_err(err, errlen, "no \"=>\"");
        return -1;
    }
    rule_t r;
    memset(&r, 0, sizeof(r));
    int pl = parse_hex_span(text, arrow, r.prefix, RULES_PREFIX_MAX);
    if (pl < 1) {
        set_err(err, errlen, "prefix: 1..16 bytes hex");
        return -1;
    }
    r.prefix_len = (uint8_t)pl;

    // Tail: packets via "|", settings at the end.
    const char *s = arrow + 2;
    const char *end = s + strlen(s);
    const char *opt = end;
    const char *w;
    if ((w = find_word(s, end, "delay")) && w < opt) opt = w;
    if ((w = find_word(s, end, "once")) && w < opt) opt = w;
    if ((w = find_word(s, end, "+std")) && w < opt) opt = w;
    if (opt < end) {
        // parse parameters
        const char *p = opt;
        while (p < end) {
            while (p < end && isspace((unsigned char)*p)) p++;
            if (p >= end) break;
            if (!strncmp(p, "delay", 5) && (p + 5 == end || isspace((unsigned char)p[5]))) {
                p += 5;
                char *q;
                unsigned long ms = strtoul(p, &q, 10);
                if (q == p || ms > 60000) {
                    set_err(err, errlen, "delay < ms >, 0..60000");
                    return -1;
                }
                r.delay_ms = (uint32_t)ms;
                p = q;
            } else if (!strncmp(p, "once", 4) && (p + 4 == end || isspace((unsigned char)p[4]))) {
                r.once = true;
                p += 4;
            } else if (!strncmp(p, "+std", 4) && (p + 4 == end || isspace((unsigned char)p[4]))) {
                r.std = true;
                p += 4;
            } else {
                set_err(err, errlen, "after packets only delay < ms >, once, +std are allowed");
                return -1;
            }
        }
    }
    // packets
    const char *seg = s;
    while (seg < opt) {
        const char *bar = seg;
        while (bar < opt && *bar != '|') bar++;
        if (r.out_n >= RULES_OUT_MAX) {
            set_err(err, errlen, "no more than 4 packets in a rule");
            return -1;
        }
        int n = parse_hex_span(seg, bar, r.out[r.out_n], RULES_PAYLOAD_MAX);
        if (n < 0) {
            set_err(err, errlen, "packet: hex, up to 64 bytes");
            return -1;
        }
        if (n == 1) {
            set_err(err, errlen, "packet: minimum 2 bytes (lingo, cmd)");
            return -1;
        }
        if (n >= 2) r.out_len[r.out_n++] = (uint8_t)n;
        else if (bar < opt) {  // empty segment between “|”
            set_err(err, errlen, "empty packet between “|”");
            return -1;
        }
        seg = bar < opt ? bar + 1 : opt;
    }
    if (r.out_n == 0 && !r.std) {
        // a rule without packets = “silence” for this command; allowed
    }
    snprintf(r.text, sizeof(r.text), "%s", text);
    rules[nrules] = r;
    return nrules++;
}

bool rules_del(int index) {
    if (index < 0 || index >= nrules) return false;
    memmove(&rules[index], &rules[index + 1], (size_t)(nrules - index - 1) * sizeof(rule_t));
    nrules--;
    return true;
}

void rules_clear(void) {
    nrules = 0;
    npend = 0;
}

int rules_count(void) { return nrules; }

int rules_pending(void) { return npend; }

bool rules_format(int index, char *out, size_t outlen) {
    if (index < 0 || index >= nrules) return false;
    snprintf(out, outlen, "%d: %s  [triggered %lu]", index, rules[index].text, (unsigned long)rules[index].hits);
    return true;
}

static void enqueue(uint64_t due, const uint8_t *d, uint8_t len) {
    if (npend >= RULES_PENDING_MAX) return;  // overflow: the reply is lost (visible in the log — no "iap>")
    pend[npend].due_us = due;
    memcpy(pend[npend].data, d, len);
    pend[npend].len = len;
    npend++;
}

bool rules_on_packet(const uint8_t *payload, size_t len) {
    for (int i = 0; i < nrules; i++) {
        rule_t *r = &rules[i];
        if (r->once && r->hits) continue;
        if (len < r->prefix_len || memcmp(payload, r->prefix, r->prefix_len) != 0) continue;
        r->hits++;
        uint64_t due = (clock_fn ? clock_fn() : 0) + (uint64_t)r->delay_ms * 1000;
        for (int k = 0; k < r->out_n; k++) enqueue(due, r->out[k], r->out_len[k]);
        return !r->std;  // the first suitable rule applies
    }
    return false;
}

void rules_task(rules_send_fn send) {
    if (!npend || !send) return;
    uint64_t now = clock_fn ? clock_fn() : 0;
    int i = 0;
    while (i < npend) {
        if (pend[i].due_us <= now) {
            pending_t p = pend[i];
            memmove(&pend[i], &pend[i + 1], (size_t)(npend - i - 1) * sizeof(pending_t));
            npend--;
            send(p.data, p.len);  // the order of packets of one rule is preserved
        } else {
            i++;
        }
    }
}
