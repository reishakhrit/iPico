// Makeup gain arithmetic (IPICO-130). Pure functions, no hardware, so they can be checked on the host.
// Gains are Q8: 256 = 1x, 1024 = 4x (the upper limit). Integer division truncates (rounds down).
#ifndef GAIN_H
#define GAIN_H

#include <stdint.h>

#define GAIN_UNITY 256u
#define GAIN_MAX_Q8 1024u  // limit of the makeup gain: 4x

// Makeup gain for the phone volume phone_permille (0..1000; -1 — not known) against the reference ref_permille.
// Known volume at or above the reference, or unknown: 1x. Volume 0: the limit. Otherwise ref/phone, up to the limit.
uint32_t makeup_gain_q8(int phone_permille, uint32_t ref_permille);

// User volume gain (Q8) multiplied by the makeup gain (Q8), limited to GAIN_MAX_Q8.
uint32_t combine_gain_q8(uint32_t user_q8, uint32_t makeup_q8);

#endif
