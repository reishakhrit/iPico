// Integer AAC-LC decoder based on FFmpeg (port, LGPL 2.1+): raw AAC frames → PCM int16 stereo.
#ifndef AAC_DEC_H
#define AAC_DEC_H

#include <stdbool.h>
#include <stdint.h>

// sample_rate: 44100 or 48000, channels: 1 or 2. A repeated call re-creates the decoder.
bool aac_dec_init(uint32_t sample_rate, int channels);
void aac_dec_close(void);

// One raw AAC frame (without LATM/ADTS) → PCM int16, alternating L,R (for mono, one channel per frame).
// Returns the number of frames per channel (usually 1024), 0 — frame without sound, < 0 — error. max_frames — size of out in frames.
int aac_dec_decode(const uint8_t *raw, uint32_t len, int16_t *out, int max_frames);

// How many bytes of heap the decoder takes (for STAT/ diagnostics).
uint32_t aac_dec_heap_bytes(void);

// Diagnostics: time of last initialization (us), decoder stack used (bytes), stage tag (for reset by watchdog timer)
uint32_t aac_dec_init_us(void);
uint32_t aac_dec_stack_used(void);
uint32_t aac_dec_last_mark(void);   // tag of the last stage; survives a watchdog reset (ARM)
void aac_dec_mark(uint32_t id);     // set a stage label (ARM: watchdog timer scratch register)

#endif
