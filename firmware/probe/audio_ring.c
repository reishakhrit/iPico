#include "audio_ring.h"

#include <stdint.h>
#include <string.h>

#define MASK (AUDIO_RING_FRAMES - 1u)
#define SMASK (AUDIO_STAGE_FRAMES - 1u)

void audio_ring_init(audio_ring_t *r) {
    memset(r, 0, sizeof(*r));
    r->volume = 256;
    r->jump_thr = 4000;
    audio_ring_period_reset(r);
}

void audio_ring_period_reset(audio_ring_t *r) {
    r->lvl_min = INT32_MAX;
    r->lvl_max = INT32_MIN;
    r->jumps = 0;
    r->lost_frames = 0;
    r->peak = 0;
}

int32_t audio_ring_level(const audio_ring_t *r) { return (int32_t)(int64_t)(r->wr - r->rd); }

int32_t audio_ring_total(const audio_ring_t *r) { return audio_ring_level(r) + (int32_t)(r->st_wr - r->st_rd); }

// Clamp to int16: with gain above 256 (makeup gain, IPICO-130) a loud sample must saturate, not wrap around.
// For g <= 256 the clamp never changes a value, so the output for the usual volume is the same as before.
static inline int32_t sat16(int32_t v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

static inline uint32_t scale_word(uint32_t w, uint32_t g) {  // g: 0..1024 (256 = unchanged; above 256 only with makeup gain)
    int32_t l = (int16_t)(w >> 16), rr = (int16_t)w;
    l = sat16((l * (int32_t)g + 128) >> 8);
    rr = sat16((rr * (int32_t)g + 128) >> 8);
    return ((uint32_t)(uint16_t)l << 16) | (uint16_t)rr;
}

// queue → ring: keeps the ring filled up to AUDIO_RING_FILL; volume is applied here (with rounding), so it changes at once.
static void pump(audio_ring_t *r) {
    int32_t lvl = audio_ring_level(r);
    if (lvl < 0) {  // the ring buffer ran empty before the queue caught up: continue from the current read position with a small silence gap
        if (r->st_wr == r->st_rd) return;  // queue is empty too: this is an underrun, audio_ring_push will notice it.
        r->wr = r->rd + 64u;
        lvl = 64;
    }
    uint32_t room = (uint32_t)lvl >= AUDIO_RING_FILL ? 0u : AUDIO_RING_FILL - (uint32_t)lvl;
    uint32_t avail = r->st_wr - r->st_rd;
    uint32_t n = room < avail ? room : avail;
    uint32_t vol = r->volume;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t w = r->stage[(r->st_rd + i) & SMASK];
        r->buf[(r->wr + i) & MASK] = vol == 256 ? w : scale_word(w, vol);
    }
    r->wr += n;
    r->st_rd += n;
}

void audio_ring_update(audio_ring_t *r, uint32_t pos) {
    uint32_t delta = (pos - r->last_pos) & MASK;
    r->last_pos = pos & MASK;
    r->rd += delta;
    // read data is zeroed: on underrun DMA spins zeros
    uint64_t n = r->rd - r->zeroed;
    if (n >= AUDIO_RING_FRAMES) {
        memset(r->buf, 0, sizeof(r->buf));
    } else {
        for (uint64_t i = r->zeroed; i < r->rd; i++) r->buf[i & MASK] = 0;
    }
    r->zeroed = r->rd;
    pump(r);  // queue is played out after stop too
    if (r->active) {
        int32_t lv = audio_ring_total(r);
        if (lv < r->lvl_min) r->lvl_min = lv;
        if (lv > r->lvl_max) r->lvl_max = lv;
    }
}

// start or restart after underrun: ring buffer — silence up to the FILL level, the rest of the total reserve — silence in the queue
static void start(audio_ring_t *r) {
    uint64_t new_wr = r->rd + AUDIO_RING_FILL;  // the place before wr is already zero (zeroed on read)
    // after a pause, old frames could remain at the front: remove them, otherwise they will sound after the new ones.
    for (uint64_t i = new_wr; i < r->wr; i++) r->buf[i & MASK] = 0;
    r->wr = new_wr;
    r->st_rd = 0;
    r->st_wr = AUDIO_TOTAL_PREBUF - AUDIO_RING_FILL;
    memset(r->stage, 0, (size_t)r->st_wr * sizeof(uint32_t));
    r->active = true;
    r->fade_in = AUDIO_FADE_FRAMES;
}

uint32_t audio_ring_push(audio_ring_t *r, const int16_t *pcm, uint32_t n, int channels) {
    if (n == 0 || (channels != 1 && channels != 2)) return 0;
    pump(r);
    int32_t total = audio_ring_total(r);
    if (!r->active || total <= 0) {
        if (r->active) r->underruns++;
        start(r);
        total = (int32_t)AUDIO_TOTAL_PREBUF;
        r->filt = (float)AUDIO_TOTAL_TARGET;  // after start, don't pull the frequency until the level builds up
        r->last_l = pcm[0];                   // The first jump after start is not counted.
    }
    // frames are neither dropped nor repeated: audio_ring_servo adjusts the output frequency.
    // Emergency limit — only if the adjustment has not had time (strongly lagging output)
    uint32_t out = n;
    uint32_t room = (uint32_t)total >= AUDIO_TOTAL_HARD ? 0u : AUDIO_TOTAL_HARD - (uint32_t)total;
    if (out > room) {
        r->overruns++;
        r->lost_frames += out - room;
        out = room;
    }
    for (uint32_t i = 0; i < out; i++) {
        int32_t l = pcm[i * (uint32_t)channels];
        int32_t rr = channels == 2 ? pcm[i * 2u + 1u] : l;
        uint32_t a = (uint32_t)(l < 0 ? -l : l), b = (uint32_t)(rr < 0 ? -rr : rr);
        if (a > r->peak) r->peak = a;
        if (b > r->peak) r->peak = b;
        uint32_t d = (uint32_t)(l > r->last_l ? l - r->last_l : r->last_l - l);
        if (d > r->jump_thr) r->jumps++;
        r->last_l = l;
        if (r->fade_in) {  // smooth start: volume from 0 to 1 over AUDIO_FADE_FRAMES frames
            uint32_t g = ((AUDIO_FADE_FRAMES - r->fade_in) * 256u) / AUDIO_FADE_FRAMES;
            l = (l * (int32_t)g + 128) >> 8;
            rr = (rr * (int32_t)g + 128) >> 8;
            r->fade_in--;
        }
        r->stage[(r->st_wr + i) & SMASK] = ((uint32_t)(uint16_t)l << 16) | (uint16_t)rr;
    }
    r->st_wr += out;
    r->frames_in += n;
    pump(r);
    return out;
}

void audio_ring_stop(audio_ring_t *r) {
    // smooth fade-out of the last AUDIO_FADE_FRAMES frames: first in the queue, then in the ring not yet read by DMA
    uint32_t sl = r->st_wr - r->st_rd;
    int32_t ring_ahead = audio_ring_level(r);
    for (uint32_t j = 0; j < AUDIO_FADE_FRAMES; j++) {
        uint32_t g = (j * 256u) / AUDIO_FADE_FRAMES;  // j = 0 — the last frame, volume 0
        if (j < sl) {
            uint32_t idx = (r->st_wr - 1u - j) & SMASK;
            r->stage[idx] = scale_word(r->stage[idx], g);
        } else if (ring_ahead > (int32_t)(j - sl)) {
            uint64_t idx = (r->wr - 1u - (j - sl)) & MASK;
            r->buf[idx] = scale_word(r->buf[idx], g);
        } else {
            break;
        }
    }
    r->active = false;
    r->adj = 0;
}

void audio_ring_flush(audio_ring_t *r) {
    for (uint64_t i = r->rd; i < r->wr; i++) r->buf[i & MASK] = 0;
    r->wr = r->rd;
    r->st_rd = r->st_wr = 0;
    r->active = false;
    r->adj = 0;
}

static bool adj_frozen;  // freeze of the correction for the ADJ-0 measurement (adjfreeze command): the correction is constant, the level filter keeps counting
static float adj_fixed;

void audio_ring_freeze(bool on, float adj) {
    adj_frozen = on;
    adj_fixed = adj;
}

float audio_ring_servo(audio_ring_t *r) {
    if (!r->active) {
        r->adj = 0;
        return 0;
    }
    float lvl = (float)audio_ring_total(r);
    r->filt += (lvl - r->filt) * 0.1f;  // smoothing ~1 s (calls once in 100 ms)
    if (adj_frozen) {
        r->adj = adj_fixed;
        return adj_fixed;
    }
    float c = (r->filt - (float)AUDIO_TOTAL_TARGET) * 2.5e-6f;  // 1000 extra frames = +0,25 %
    if (c > 0.005f) c = 0.005f;
    if (c < -0.005f) c = -0.005f;
    r->adj = c;
    return c;
}
