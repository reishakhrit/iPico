// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/audio_ring.c firmware/probe/tests/test_audio_ring.c -o /tmp/test_audio_ring
#include <stdio.h>
#include <string.h>

#include "audio_ring.h"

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

static audio_ring_t r;
static uint32_t pos;  // "DMA position"
static uint32_t out[200000];  // everything read by DMA
static size_t out_n;

static void dma_run(uint32_t frames) {
    pos = (pos + frames) & (AUDIO_RING_FRAMES - 1);
    audio_ring_update(&r, pos);
}

// DMA reads frames: the words go to out (before the read count is zeroed), then the position update (which also moves the queue into the ring)
static void drain(uint32_t frames) {
    while (frames) {
        uint32_t k = frames < 128 ? frames : 128;
        for (uint32_t i = 0; i < k; i++) out[out_n++] = r.buf[(pos + i) & (AUDIO_RING_FRAMES - 1)];
        dma_run(k);
        frames -= k;
    }
}

static int16_t lw(uint32_t w) { return (int16_t)(w >> 16); }

static void block(int16_t l, int16_t rr, uint32_t n, int ch) {
    int16_t pcm[256 * 2];
    for (uint32_t i = 0; i < n; i++) {
        pcm[i * (uint32_t)ch] = l;
        if (ch == 2) pcm[i * 2 + 1] = rr;
    }
    audio_ring_push(&r, pcm, n, ch);
}

// Source and output with their own rates (offset — how much faster the source is than the output; share), step 10 ms,
// adjustment by audio_ring_servo every 100 ms, as in audio_out.c. ticks — number of 100 ms steps.
// A2DP packets arrive about once every 11 ms (256 frames), so the source writes in blocks of 128 frames.
static void simulate(double offset, int ticks, double *final_adj) {
    audio_ring_init(&r);
    pos = 0;
    double adj = 0, src_acc = 0, out_acc = 0;
    for (int t = 0; t < ticks; t++) {
        for (int sub = 0; sub < 10; sub++) {
            src_acc += 441.0 * (1.0 + offset);
            while (src_acc >= 128.0) {
                block(1000, -1000, 128, 2);
                src_acc -= 128.0;
            }
            out_acc += 441.0 * (1.0 + adj);
            uint32_t n = (uint32_t)out_acc;
            out_acc -= n;
            dma_run(n);
        }
        adj = audio_ring_servo(&r);
    }
    *final_adj = adj;
}

int main(void) {
    // Start: total reserve, ring buffer filled up to FILL, the rest in the queue
    audio_ring_init(&r);
    pos = 0;
    block(1000, -1000, 128, 2);
    CHECK(audio_ring_total(&r) == (int32_t)AUDIO_TOTAL_PREBUF + 128, "total level after start: %d", audio_ring_total(&r));
    CHECK(audio_ring_level(&r) == (int32_t)AUDIO_RING_FILL, "ring buffer level after start %d", audio_ring_level(&r));

    // order and smooth start: silence for the whole length of the reserve, then ramp up over FADE frames, then steady sound without loss
    audio_ring_init(&r);
    pos = 0;
    out_n = 0;
    for (int i = 0; i < 7; i++) block(1000, -1000, 128, 2);  // 896 frames
    drain(AUDIO_TOTAL_PREBUF + 896 + 200);
    uint32_t zeros_head = 0, full = 0;
    for (size_t i = 0; i < AUDIO_TOTAL_PREBUF; i++) zeros_head += out[i] == 0;
    CHECK(zeros_head == AUDIO_TOTAL_PREBUF, "reserve — silence: zeros %u of %u", zeros_head, AUDIO_TOTAL_PREBUF);
    int mono_ok = 1;
    for (size_t i = AUDIO_TOTAL_PREBUF + 1; i < AUDIO_TOTAL_PREBUF + AUDIO_FADE_FRAMES; i++)
        if (lw(out[i]) < lw(out[i - 1])) mono_ok = 0;
    CHECK(mono_ok && lw(out[AUDIO_TOTAL_PREBUF]) == 0, "volume ramp is not monotonic or does not start from zero");
    CHECK(lw(out[AUDIO_TOTAL_PREBUF + AUDIO_FADE_FRAMES - 1]) >= 990, "ramp did not reach full volume: %d",
          lw(out[AUDIO_TOTAL_PREBUF + AUDIO_FADE_FRAMES - 1]));
    for (size_t i = AUDIO_TOTAL_PREBUF + AUDIO_FADE_FRAMES; i < AUDIO_TOTAL_PREBUF + 896; i++)
        full += out[i] == (((uint32_t)(uint16_t)1000 << 16) | (uint16_t)-1000);
    CHECK(full == 896 - AUDIO_FADE_FRAMES, "full-volume frames %u (waiting for %u)", full, 896 - AUDIO_FADE_FRAMES);
    uint32_t tail_zero = 0;
    for (size_t i = AUDIO_TOTAL_PREBUF + 896; i < out_n; i++) tail_zero += out[i] == 0;
    CHECK(tail_zero == 200, "after silence: zeros %u of 200", tail_zero);

    // mono duplicated to both channels
    audio_ring_init(&r);
    pos = 0;
    out_n = 0;
    block(500, 0, 256, 1);
    block(500, 0, 256, 1);
    drain(AUDIO_TOTAL_PREBUF + 512);
    CHECK(out[AUDIO_TOTAL_PREBUF + 400] == (((uint32_t)500 << 16) | 500u), "mono %08x", out[AUDIO_TOTAL_PREBUF + 400]);

    // Volume 50 % (applied when switching to ring buffer, rounded)
    audio_ring_init(&r);
    pos = 0;
    out_n = 0;
    r.volume = 128;
    block(1000, -1000, 256, 2);
    block(1000, -1000, 256, 2);
    drain(AUDIO_TOTAL_PREBUF + 512);
    CHECK(out[AUDIO_TOTAL_PREBUF + 400] == (((uint32_t)(uint16_t)500 << 16) | (uint16_t)-500), "volume %08x",
          out[AUDIO_TOTAL_PREBUF + 400]);
    // rounding: 3 × 128/256 = 1,5 → 2 (previously truncated to 1)
    audio_ring_init(&r);
    pos = 0;
    out_n = 0;
    r.volume = 128;
    for (int i = 0; i < 4; i++) block(3, 3, 128, 2);
    drain(AUDIO_TOTAL_PREBUF + 512);
    CHECK(lw(out[AUDIO_TOTAL_PREBUF + 400]) == 2, "Volume rounding: %d (waiting for 2)", lw(out[AUDIO_TOTAL_PREBUF + 400]));

    // Underrun: the writer went silent — silence instead of the old sound, counter +1, new block again with reserve
    // total reserve after the start and one block of 128 frames: PREBUF + 128; reads with a reserve above it
    const uint32_t queued = AUDIO_TOTAL_PREBUF + 128u;
    audio_ring_init(&r);
    pos = 0;
    out_n = 0;
    block(7, 7, 128, 2);
    CHECK(audio_ring_total(&r) == (int32_t)queued, "reserve before underrun %d (waiting for %u)", audio_ring_total(&r), queued);
    drain(queued + 512);
    CHECK(audio_ring_total(&r) <= 0, "waiting for underrun, total level %d", audio_ring_total(&r));
    uint32_t nonzero = 0;
    for (uint32_t i = 0; i < AUDIO_RING_FRAMES; i++) nonzero += r.buf[i] != 0;
    CHECK(nonzero == 0, "After underrun, data remained in the ring: %u words", nonzero);
    block(9, 9, 128, 2);
    CHECK(r.underruns == 1, "underruns=%u", r.underruns);
    CHECK(audio_ring_total(&r) >= (int32_t)AUDIO_TOTAL_PREBUF, "after underrun, total level %d", audio_ring_total(&r));

    // frequency mismatch ±0,3 % (real ~0,01–0,05 %): no underruns, no overruns, no lost frames
    double adj;
    simulate(+0.003, 1200, &adj);  // 2 minutes, the source is faster
    CHECK(r.underruns == 0 && r.overruns == 0 && r.lost_frames == 0, "fast source: under=%u over=%u lost=%u",
          r.underruns, r.overruns, r.lost_frames);
    CHECK(adj > 0.002 && adj < 0.004, "Fast source: %.5f correction (waiting for about +0,003)", adj);
    CHECK(audio_ring_total(&r) > 3000 && audio_ring_total(&r) < (int32_t)AUDIO_TOTAL_HARD - 1000, "Fast source: level %d",
          audio_ring_total(&r));
    simulate(-0.003, 1200, &adj);  // slower source
    CHECK(r.underruns == 0 && r.overruns == 0 && r.lost_frames == 0, "Slow source: under=%u over=%u lost=%u",
          r.underruns, r.overruns, r.lost_frames);
    CHECK(adj < -0.002 && adj > -0.004, "Slow source: %.5f correction (waiting for about -0,003)", adj);
    CHECK(audio_ring_total(&r) > 2000, "Slow source: level %d", audio_ring_total(&r));
    simulate(0.0, 600, &adj);  // frequency matched
    CHECK(r.underruns == 0 && r.overruns == 0, "smooth flow: under=%u over=%u", r.underruns, r.overruns);
    CHECK(adj > -0.0015 && adj < 0.0015, "steady flow: %.5f correction", adj);

    // Stop with remainder: old frames do not play after new ones
    audio_ring_init(&r);
    pos = 0;
    for (int i = 0; i < 20; i++) block(5, 5, 128, 2);
    audio_ring_stop(&r);
    block(9, 9, 128, 2);
    uint32_t stale = 0;
    for (uint64_t i = r.rd + AUDIO_RING_FILL; i < r.rd + AUDIO_RING_FRAMES; i++) stale += r.buf[i & (AUDIO_RING_FRAMES - 1)] != 0;
    CHECK(stale == 0, "after stop, old frames remain ahead: %u", stale);

    // Smooth stop: the latest AUDIO_FADE_FRAMES frames fade to zero without clicking
    audio_ring_init(&r);
    pos = 0;
    out_n = 0;
    for (int i = 0; i < 40; i++) block(1000, -1000, 128, 2);
    audio_ring_stop(&r);
    drain(20000);
    size_t last = 0;
    for (size_t i = 0; i < out_n; i++)
        if (out[i] != 0) last = i;
    int down_ok = 1;
    for (size_t i = last - (AUDIO_FADE_FRAMES - 2); i <= last; i++)
        if (lw(out[i]) > lw(out[i - 1])) down_ok = 0;
    CHECK(down_ok && lw(out[last]) <= 8, "Fade before silence is not smooth: last %d", lw(out[last]));

    // overflow: huge queue is cut, loss is counted, index is not corrupted
    audio_ring_init(&r);
    pos = 0;
    for (int i = 0; i < 120; i++) block(3, 3, 128, 2);
    CHECK(r.overruns > 0 && r.lost_frames > 0, "waiting for overrun, over=%u lost=%u", r.overruns, r.lost_frames);
    CHECK(audio_ring_total(&r) <= (int32_t)AUDIO_TOTAL_HARD, "level at overflow %d", audio_ring_total(&r));

    // reset (change of frequency): ring buffer and queue are empty, the next push will start with the reserve
    audio_ring_init(&r);
    pos = 0;
    for (int i = 0; i < 10; i++) block(5, 5, 128, 2);
    audio_ring_flush(&r);
    uint32_t left = 0;
    for (uint32_t i = 0; i < AUDIO_RING_FRAMES; i++) left += r.buf[i] != 0;
    CHECK(audio_ring_total(&r) == 0 && !r.active && left == 0, "after reset: level %d, words %u", audio_ring_total(&r), left);

    // Metrics: jumps and min/max level
    audio_ring_init(&r);
    pos = 0;
    r.jump_thr = 4000;
    block(100, 100, 64, 2);
    block(9000, 9000, 64, 2);  // jump of 8900 between blocks
    CHECK(r.jumps == 1, "jumps %u (waiting for 1)", r.jumps);
    dma_run(128);
    CHECK(r.lvl_min <= r.lvl_max && r.lvl_max > 0, "min/max level %d/%d", r.lvl_min, r.lvl_max);
    audio_ring_period_reset(&r);
    CHECK(r.jumps == 0 && r.lost_frames == 0 && r.peak == 0, "period reset");

    // Correction freeze (ADJ-0): with on servo returns exactly adj and does not depend on the level; with off — the usual adjustment
    audio_ring_init(&r);
    pos = 0;
    for (int i = 0; i < 20; i++) block(5, 5, 128, 2);  // level above target
    CHECK(audio_ring_total(&r) > (int32_t)AUDIO_TOTAL_TARGET, "Freeze: level above target %d", audio_ring_total(&r));
    for (int i = 0; i < 20; i++) audio_ring_servo(&r);  // level filter catches up, the usual correction is noticeably > 0
    audio_ring_freeze(false, 0.0f);
    float free_hi = audio_ring_servo(&r);
    CHECK(free_hi > 0.0015f, "%.5f correction without freeze at high level (waiting for > 0)", free_hi);
    audio_ring_freeze(true, 0.001f);
    CHECK(audio_ring_servo(&r) == 0.001f && r.adj == 0.001f, "Freezing, high level: servo %.6f adj %.6f (waiting for 0,001)",
          audio_ring_servo(&r), r.adj);
    // low level: correction is still exactly adj
    int32_t t0 = audio_ring_total(&r);
    drain((uint32_t)(t0 - (int32_t)AUDIO_TOTAL_TARGET + 1000));  // Total reserve drops to target − 1000
    CHECK(audio_ring_total(&r) < (int32_t)AUDIO_TOTAL_TARGET, "Freeze: level below target %d", audio_ring_total(&r));
    int frozen_ok = 1;
    for (int i = 0; i < 30; i++) {  // level filter goes below target, freeze correction is still 0,001
        frozen_ok = frozen_ok && audio_ring_servo(&r) == 0.001f && r.adj == 0.001f;
    }
    CHECK(frozen_ok, "Freeze, low level: correction is not equal to 0,001");
    // off: back to the usual adjustment (below the target — correction is negative and equals the formula from the filter)
    audio_ring_freeze(false, 0.0f);
    float free_lo = audio_ring_servo(&r);
    float expect = (r.filt - (float)AUDIO_TOTAL_TARGET) * 2.5e-6f;
    if (expect > 0.005f) expect = 0.005f;
    if (expect < -0.005f) expect = -0.005f;
    CHECK(free_lo < 0 && free_lo != 0.001f, "After freeze, correction %.6f (waiting for negative)", free_lo);
    CHECK(free_lo - expect < 1e-7f && expect - free_lo < 1e-7f, "after freeze, correction %.7f, formula %.7f", free_lo, expect);
    CHECK(r.adj == free_lo, "after freeze r->adj %.7f != return %.7f", r.adj, free_lo);
    audio_ring_freeze(false, 0.0f);  // At the end of the test, the freeze is off.

    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("test_audio_ring: all passed\n");
    return 0;
}
