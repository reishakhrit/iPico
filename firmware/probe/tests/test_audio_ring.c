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

static void dma_run(uint32_t frames) {
    pos = (pos + frames) & (AUDIO_RING_FRAMES - 1);
    audio_ring_update(&r, pos);
}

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
    audio_ring_init(&r);
    pos = 0;

    // Start: the first block goes after the reserve; before it — silence
    block(1000, -1000, 128, 2);
    CHECK(audio_ring_level(&r) == (int32_t)AUDIO_RING_PREBUF + 128, "level after start %d", audio_ring_level(&r));
    CHECK(r.buf[0] == 0 && r.buf[AUDIO_RING_PREBUF - 1] == 0, "reserve — silence");
    CHECK(r.buf[AUDIO_RING_PREBUF] == (((uint32_t)(uint16_t)1000 << 16) | (uint16_t)-1000), "word format %08x",
          r.buf[AUDIO_RING_PREBUF]);

    // mono duplicated to both channels
    audio_ring_init(&r);
    pos = 0;
    block(500, 0, 8, 1);
    CHECK(r.buf[AUDIO_RING_PREBUF] == (((uint32_t)500 << 16) | 500u), "mono %08x", r.buf[AUDIO_RING_PREBUF]);

    // volume 50 %
    audio_ring_init(&r);
    pos = 0;
    r.volume = 128;
    block(1000, -1000, 4, 2);
    CHECK(r.buf[AUDIO_RING_PREBUF] == (((uint32_t)(uint16_t)500 << 16) | (uint16_t)-500), "volume %08x",
          r.buf[AUDIO_RING_PREBUF]);

    // Underrun: the writer went silent — silence instead of the old sound, counter +1, new block again with reserve
    audio_ring_init(&r);
    pos = 0;
    block(7, 7, 128, 2);
    for (int i = 0; i < 60; i++) dma_run(128);  // read 7680 frames, written ~3200
    CHECK(audio_ring_level(&r) <= 0, "waiting for underrun, level %d", audio_ring_level(&r));
    uint32_t nonzero = 0;
    for (uint32_t i = 0; i < AUDIO_RING_FRAMES; i++) nonzero += r.buf[i] != 0;
    CHECK(nonzero == 0, "After underrun, data remained in the ring: %u words", nonzero);
    block(9, 9, 128, 2);
    CHECK(r.underruns == 1, "underruns=%u", r.underruns);
    CHECK(audio_ring_level(&r) >= (int32_t)AUDIO_RING_PREBUF, "after underrun, level %d", audio_ring_level(&r));

    // frequency mismatch ±0,3 % (real ~0,01–0,05 %): no underruns, no overruns, no lost frames
    double adj;
    simulate(+0.003, 1200, &adj);  // 2 minutes, the source is faster
    CHECK(r.underruns == 0 && r.overruns == 0 && r.lost_frames == 0, "fast source: under=%u over=%u lost=%u",
          r.underruns, r.overruns, r.lost_frames);
    CHECK(adj > 0.002 && adj < 0.004, "Fast source: %.5f correction (waiting for about +0,003)", adj);
    CHECK(audio_ring_level(&r) > 1000 && audio_ring_level(&r) < (int32_t)AUDIO_RING_HARD - 1000, "Fast source: level %d",
          audio_ring_level(&r));
    simulate(-0.003, 1200, &adj);  // slower source
    CHECK(r.underruns == 0 && r.overruns == 0 && r.lost_frames == 0, "Slow source: under=%u over=%u lost=%u",
          r.underruns, r.overruns, r.lost_frames);
    CHECK(adj < -0.002 && adj > -0.004, "Slow source: %.5f correction (waiting for about -0,003)", adj);
    CHECK(audio_ring_level(&r) > 1000, "Slow source: level %d", audio_ring_level(&r));
    simulate(0.0, 600, &adj);  // frequency matched
    CHECK(r.underruns == 0 && r.overruns == 0, "smooth flow: under=%u over=%u", r.underruns, r.overruns);
    CHECK(adj > -0.0015 && adj < 0.0015, "steady flow: %.5f correction", adj);

    // Stop with remainder: old frames do not play after new ones
    audio_ring_init(&r);
    pos = 0;
    for (int i = 0; i < 20; i++) block(5, 5, 128, 2);  // ~2560 frames above the reserve
    audio_ring_stop(&r);
    block(9, 9, 128, 2);
    uint32_t stale = 0;
    for (uint64_t i = r.rd + AUDIO_RING_PREBUF + 130; i < r.rd + AUDIO_RING_FRAMES; i++)
        stale += r.buf[i & (AUDIO_RING_FRAMES - 1)] != 0;
    CHECK(stale == 0, "after stop, old frames remain ahead: %u", stale);

    // overflow: huge queue is cut, loss is counted, index is not corrupted
    audio_ring_init(&r);
    pos = 0;
    for (int i = 0; i < 100; i++) block(3, 3, 128, 2);
    CHECK(r.overruns > 0 && r.lost_frames > 0, "waiting for overrun, over=%u lost=%u", r.overruns, r.lost_frames);
    CHECK(audio_ring_level(&r) <= (int32_t)AUDIO_RING_HARD, "level at overflow %d", audio_ring_level(&r));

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

    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("test_audio_ring: all passed\n");
    return 0;
}
