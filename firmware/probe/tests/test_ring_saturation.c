// Ring buffer volume saturation (IPICO-130, makeup gain): audio_ring.c scale_word through audio_ring_push and audio_ring_update.
// Host only. The gain is ring.volume (0..1024, 256 = unchanged); above 256 a sample must saturate, not wrap around.
// cc -std=c11 -Wall -Wextra -I firmware/probe firmware/probe/audio_ring.c firmware/probe/tests/test_ring_saturation.c -o /tmp/test_ring_saturation
#include <stdint.h>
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
static uint32_t pos;
static uint32_t out[40000];

// Frames the stream outputs before our first frame: the ring fill (AUDIO_RING_FILL) plus the queue silence
// written by start() (AUDIO_TOTAL_PREBUF - AUDIO_RING_FILL). Our frame is therefore output number AUDIO_TOTAL_PREBUF.
#define FIRST_OUT AUDIO_TOTAL_PREBUF

static void dma_run(uint32_t frames) {
    pos = (pos + frames) & (AUDIO_RING_FRAMES - 1);
    audio_ring_update(&r, pos);
}

// DMA reads frames: the words go to out, then the position update (which also moves the queue into the ring).
static void drain(uint32_t frames) {
    uint32_t n = 0;
    while (frames) {
        uint32_t k = frames < 128 ? frames : 128;
        for (uint32_t i = 0; i < k; i++) out[n++] = r.buf[(pos + i) & (AUDIO_RING_FRAMES - 1)];
        dma_run(k);
        frames -= k;
    }
}

// After start, the first AUDIO_FADE_FRAMES (256) frames fade in (gain 0..1), so the test reads a frame after the fade.
#define N_FRAMES 512
#define CHECK_FRAME (N_FRAMES - 1)

// Push N_FRAMES stereo frames (l, rr) at volume v and return what the DMA reads for the last one.
static uint32_t one_frame(int16_t l, int16_t rr, uint32_t v) {
    static int16_t pcm[2 * N_FRAMES];
    for (uint32_t i = 0; i < N_FRAMES; i++) {
        pcm[2 * i] = l;
        pcm[2 * i + 1] = rr;
    }
    audio_ring_init(&r);
    r.volume = v;
    pos = 0;
    audio_ring_push(&r, pcm, N_FRAMES, 2);
    drain(FIRST_OUT + N_FRAMES);
    return out[FIRST_OUT + CHECK_FRAME];
}

static int16_t left(uint32_t w) { return (int16_t)(w >> 16); }
static int16_t right(uint32_t w) { return (int16_t)(w & 0xFFFF); }

// Unchanged volume (256): no clamp is needed, output equals input.
static void test_unity(void) {
    uint32_t w = one_frame(20000, -20000, 256);
    CHECK(left(w) == 20000 && right(w) == -20000, "256: 20000/-20000 unchanged, got %d/%d", left(w), right(w));
    w = one_frame(-32768, 32767, 256);
    CHECK(left(w) == -32768 && right(w) == 32767, "256: full scale unchanged, got %d/%d", left(w), right(w));
    w = one_frame(0, 0, 256);
    CHECK(left(w) == 0 && right(w) == 0, "256: silence unchanged");
}

// Below unity: attenuation, no clipping involved.
static void test_attenuation(void) {
    uint32_t w = one_frame(20000, -20000, 128);
    CHECK(left(w) == 10000 && right(w) == -10000, "128 (0.5x): 10000/-10000, got %d/%d", left(w), right(w));
}

// 2x (512): exact values inside the range, saturation outside it.
static void test_2x_saturation(void) {
    uint32_t w = one_frame(1000, -1000, 512);
    CHECK(left(w) == 2000 && right(w) == -2000, "512: 1000 -> 2000, got %d/%d", left(w), right(w));
    w = one_frame(20000, -20000, 512);
    CHECK(left(w) == 32767, "512: 20000 saturates to 32767 (no wrap), got %d", left(w));
    CHECK(right(w) == -32768, "512: -20000 saturates to -32768 (no wrap), got %d", right(w));
}

// 4x (1024, the limit): exact inside the range, saturation above it, no sign flip at the top.
static void test_4x_limit(void) {
    uint32_t w = one_frame(8000, -8000, 1024);
    CHECK(left(w) == 32000 && right(w) == -32000, "1024: 8000 -> 32000, got %d/%d", left(w), right(w));
    w = one_frame(20000, -20000, 1024);
    CHECK(left(w) == 32767 && right(w) == -32768, "1024: 20000/-20000 clip, got %d/%d", left(w), right(w));
    w = one_frame(32767, -32768, 1024);
    CHECK(left(w) == 32767 && right(w) == -32768, "1024: full scale clips and stays, got %d/%d", left(w), right(w));
}

// Rounding: the code adds 128 before the shift by 8, so .5 rounds toward +infinity.
static void test_rounding(void) {
    uint32_t w = one_frame(1, -1, 384);  // 1.5x
    CHECK(left(w) == 2, "384: 1 * 1.5 rounds to 2, got %d", left(w));
    CHECK(right(w) == -1, "384: -1 * 1.5 = -1.5 rounds toward +inf to -1, got %d", right(w));
}

int main(void) {
    test_unity();
    test_attenuation();
    test_2x_saturation();
    test_4x_limit();
    test_rounding();
    if (!failures) printf("OK: all ring saturation tests passed\n");
    return failures ? 1 : 0;
}
