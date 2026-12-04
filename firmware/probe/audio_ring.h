// PCM ring for I2S output. DMA reads the ring endlessly in a loop (no 64-bit words: 1 frame = 1 word
// (left << 16) | right), the manufacturer writes in front of the reader. Everything that DMA has already read is reset.
// So on underrun, silence comes out, not a repeat of old sound. Logic without hardware: test on Mac
// (tests/test_audio_ring.c), the DMA read position is passed by audio_out.c.
#ifndef AUDIO_RING_H
#define AUDIO_RING_H

#include <stdbool.h>
#include <stdint.h>

#define AUDIO_RING_FRAMES 8192u   // power of two; 8192 frames = 186 ms at 44,1 kHz (32 KB — the DMA ring-addressing limit)
#define AUDIO_STAGE_FRAMES 16384u // queue in front of the ring (power of two), 64 KB: receives bursts of packets, holds the total reserve
#define AUDIO_RING_FILL 4096u     // keep the ring buffer filled to this level (93 ms); the rest of the stock waits in the queue.
#define AUDIO_RING_TARGET AUDIO_RING_FILL  // for test tone: keep the ring filled to the FILL level
#define AUDIO_TOTAL_PREBUF 13230u // total reserve (ring buffer and queue) at start and after underrun (300 ms; was 9000 = 204 ms): maximum delivery pause 179 ms (T4), in the car the conditions are worse
#define AUDIO_TOTAL_TARGET 13230u // We smoothly adjust the output frequency to this common level
#define AUDIO_TOTAL_HARD 20000u   // above — emergency discard of incoming (until then the frequency is adjusted, frames are not lost); no more than queue + FILL
#define AUDIO_FADE_FRAMES 256u    // smooth start and stop (≈6 ms), no click at the border between sound and silence

typedef struct {
    uint32_t buf[AUDIO_RING_FRAMES];  // alignment is set by the owner (for DMA — by the size of the ring)
    uint32_t stage[AUDIO_STAGE_FRAMES];  // queue in front of the ring: (left << 16) | right, volume not yet applied
    uint32_t st_rd, st_wr;            // queue counters (difference — number of frames in it)
    uint32_t fade_in;                 // how many frames still ramp up in volume after the start
    uint64_t rd;      // frame number currently read by DMA
    uint64_t wr;      // number of the next frame to write
    uint64_t zeroed;  // everything up to this number is already zeroed
    uint32_t last_pos;
    bool active;      // stream running (after start or underrun: false)
    uint32_t volume;  // 0..256, 256 = unchanged
    uint32_t underruns, overruns;
    float filt;       // smoothed level (frames) for frequency adjustment
    float adj;        // last output frequency correction (fraction, + = faster)
    uint64_t frames_in;
    // metrics for the period (reset by audio_ring_period_reset)
    int32_t lvl_min, lvl_max;   // minimum and maximum level of ring buffer (frames)
    uint32_t jumps;             // Sample jumps between adjacent frames above jump_thr (a sign of clicks)
    uint32_t jump_thr;          // jump threshold; default 4000
    uint32_t lost_frames;       // frames discarded in an emergency due to overflow
    int32_t last_l;
    uint32_t peak;    // maximum |sample| among those received since the last reset (diagnostics: is there real sound)
} audio_ring_t;

void audio_ring_init(audio_ring_t *r);

// pos — current DMA read position in frames from the start of the ring (0 … AUDIO_RING_FRAMES-1).
// Call more often than once per half-period of the ring (45 ms).
void audio_ring_update(audio_ring_t *r, uint32_t pos);

// Put n frames into the queue (they move into the ring in audio_ring_update/audio_ring_push) (pcm: alternating L,R with channels=2, or mono with channels=1).
// Returns the number of frames received.
uint32_t audio_ring_push(audio_ring_t *r, const int16_t *pcm, uint32_t n, int channels);

// Adjusts the output frequency to the phone's frequency, so as not to drop or repeat frames (this is audible as a crackle).
// Call about once every 100 ms. Returns the share of change in output speed: + — output speeds up (ring overflowing),
// − — slow down (ring buffer empties); limited to ±0,5 %. No stream returns 0.
float audio_ring_servo(audio_ring_t *r);
// Frequency-correction freeze (ADJ-0): on — the correction is constant and equal to adj (fraction, 0 — no correction), off — normal adjustment.
void audio_ring_freeze(bool on, float adj);

// Reset the period metrics (min/max level, jumps, emergency-discarded frames, peak).
void audio_ring_period_reset(audio_ring_t *r);

// Stream stopped (pause or break): the next push starts from the reserve.
void audio_ring_stop(audio_ring_t *r);

// How many frames lie in the ring ahead of the reader (negative — underrun).
int32_t audio_ring_level(const audio_ring_t *r);

// Total reserve: ring + queue (used for frequency adjustment and the underrun count).
int32_t audio_ring_total(const audio_ring_t *r);

// Reset everything accumulated (frequency change, break): ring and queue are empty, the next push starts from the stock.
void audio_ring_flush(audio_ring_t *r);

#endif
