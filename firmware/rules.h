// The answer rules set from the console: “for an incoming iAP packet with such a beginning, answer with such packets.”
// Not hardware dependent (clock and sending are passed from outside), checked on Mac: tests/test_rules.c.
//
// Syntax:  <hex prefix> => <hex packet> [| <hex packet> …] [delay <ms>] [once] [+std]
//   prefix — the start of the useful part of the packet (lingo, cmd, data); an empty prefix (“=> …”) is not allowed;
//   packet is the useful part of the answer (lingo, cmd, data); the frame 55 LEN … CHK is added when sent;
//   delay — delay before response (ms, up to 60000); once — trigger once; +std — also built-in response.
// Example:    00 13 => 00 02 00 13 | 00 27 00 delay 20
#ifndef RULES_H
#define RULES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RULES_MAX 16
#define RULES_TEXT_MAX 160
#define RULES_PREFIX_MAX 16
#define RULES_OUT_MAX 4        // packets in one rule
#define RULES_PAYLOAD_MAX 64   // byte in one packet
#define RULES_PENDING_MAX 16   // deferred packets

typedef void (*rules_send_fn)(const uint8_t *payload, uint16_t len);
typedef uint64_t (*rules_clock_fn)(void);

void rules_init(rules_clock_fn clock);

// Add a rule from text. Returns the number (0…) or -1; on error the cause text is in err.
int rules_add(const char *text, char *err, size_t errlen);
bool rules_del(int index);
void rules_clear(void);
int rules_count(void);
// The text of a rule with its number and hit counter; false — no such rule.
bool rules_format(int index, char *out, size_t outlen);

// Incoming packet: check the rules, queue the answers.
// Returns true if the built-in response must be suppressed (a rule without +std fired).
bool rules_on_packet(const uint8_t *payload, size_t len);

// Send ripe responses. Call from the main loop.
void rules_task(rules_send_fn send);

// How many replies are waiting in the queue (for tests and status).
int rules_pending(void);

#endif
