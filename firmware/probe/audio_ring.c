#include "audio_ring.h"

#include <stdint.h>
#include <string.h>

#define MASK (AUDIO_RING_FRAMES - 1u)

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
    if (r->active) {
        int32_t lv = audio_ring_level(r);
        if (lv < r->lvl_min) r->lvl_min = lv;
        if (lv > r->lvl_max) r->lvl_max = lv;
    }
}

int32_t audio_ring_level(const audio_ring_t *r) { return (int32_t)(int64_t)(r->wr - r->rd); }

static inline uint32_t pack(int32_t l, int32_t rr, uint32_t vol) {
    if (vol != 256) {
        l = (l * (int32_t)vol) >> 8;
        rr = (rr * (int32_t)vol) >> 8;
    }
    return ((uint32_t)(uint16_t)l << 16) | (uint16_t)rr;
}

uint32_t audio_ring_push(audio_ring_t *r, const int16_t *pcm, uint32_t n, int channels) {
    if (n == 0 || (channels != 1 && channels != 2)) return 0;
    int32_t level = audio_ring_level(r);
    if (!r->active || level <= 0) {
        if (r->active) r->underruns++;
        uint64_t new_wr = r->rd + AUDIO_RING_PREBUF;  // the place before wr is already zero (zeroed on read)
        // after a pause, old frames could remain at the front: remove them, otherwise they will sound after the new ones.
        for (uint64_t i = new_wr; i < r->wr; i++) r->buf[i & MASK] = 0;
        r->wr = new_wr;
        r->active = true;
        level = (int32_t)AUDIO_RING_PREBUF;
        r->filt = (float)AUDIO_RING_TARGET;  // after start, don't pull the frequency until the level builds up
        r->last_l = pcm[0];                  // The first jump after start is not counted.
    }
    // frames are neither dropped nor repeated: audio_ring_servo adjusts the output frequency.
    // Emergency limit — only if the adjustment has not had time (strongly lagging output)
    uint32_t out = n;
    uint32_t room = (uint32_t)level >= AUDIO_RING_HARD ? 0u : AUDIO_RING_HARD - (uint32_t)level;
    if (out > room) {
        r->overruns++;
        r->lost_frames += out - room;
        out = room;
    }
    uint32_t src = 0;
    uint32_t w = (uint32_t)r->wr;
    for (uint32_t i = 0; i < out; i++) {
        int32_t l = pcm[src * (uint32_t)channels];
        int32_t rr = channels == 2 ? pcm[src * 2u + 1u] : l;
        uint32_t a = (uint32_t)(l < 0 ? -l : l), b = (uint32_t)(rr < 0 ? -rr : rr);
        if (a > r->peak) r->peak = a;
        if (b > r->peak) r->peak = b;
        uint32_t d = (uint32_t)(l > r->last_l ? l - r->last_l : r->last_l - l);
        if (d > r->jump_thr) r->jumps++;
        r->last_l = l;
        r->buf[(w + i) & MASK] = pack(l, rr, r->volume);
        src++;
    }
    r->wr += out;
    r->frames_in += n;
    return out;
}

void audio_ring_stop(audio_ring_t *r) {
    r->active = false;
    r->adj = 0;
}

float audio_ring_servo(audio_ring_t *r) {
    if (!r->active) {
        r->adj = 0;
        return 0;
    }
    float lvl = (float)audio_ring_level(r);
    r->filt += (lvl - r->filt) * 0.1f;  // smoothing ~1 s (calls once in 100 ms)
    float c = (r->filt - (float)AUDIO_RING_TARGET) * 2.5e-6f;  // 1000 extra frames = +0,25 %
    if (c > 0.005f) c = 0.005f;
    if (c < -0.005f) c = -0.005f;
    r->adj = c;
    return c;
}
