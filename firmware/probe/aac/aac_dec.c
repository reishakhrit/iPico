#include "aac_dec.h"
#ifdef __arm__
#include "../rec.h"
#endif

#include <stdlib.h>
#include <string.h>
#ifdef __arm__
#include "hardware/structs/watchdog.h"
#include "pico/time.h"
#endif

#include "libavcodec/avcodec.h"
#include "libavcodec/codec_internal.h"

#include "aac_dec_priv.h"

extern const FFCodec ff_aac_fixed_decoder;

// FFmpeg reads up to 64 bytes beyond the end of the input data: a zero tail (AV_INPUT_BUFFER_PADDING_SIZE) is required.
#define PAD 64
static uint8_t pkt_buf[2048 + PAD];
static uint8_t asc_buf[2 + PAD];
static AVCodecContext avctx;
static void *priv;
static bool ready;

// The FFmpeg decoder needs a deep stack (initialization about 14 KB, frame about 4 KB), and the main core stack on Pico is small (2 KB, etc.).
// is located in a SCRATCH_Y bank of 4 KB. So the decoder calls run on a separate static stack.
#define BIG_STACK_BYTES 24576
#ifdef __arm__
static uint8_t big_stack[BIG_STACK_BYTES] __attribute__((aligned(8)));
static void run_on_big_stack(void (*fn)(void)) {
    void *top = big_stack + BIG_STACK_BYTES;
    uint32_t saved;
    __asm volatile(
        "mov %0, sp\n"
        "mov sp, %1\n"
        "blx %2\n"
        "mov sp, %0\n"
        : "=&r"(saved)
        : "r"(top), "r"(fn)
        : "r0", "r1", "r2", "r3", "r12", "lr", "memory", "cc");
}
#else
static void run_on_big_stack(void (*fn)(void)) { fn(); }
#endif

// Stage tags: on ARM in the scratch register of the watchdog timer (they survive its reset); on Mac - the usual variable
static uint32_t mark_host;
void aac_dec_mark(uint32_t id) {
#ifdef __arm__
    watchdog_hw->scratch[0] = id;
    rec_mark(id);
#else
    mark_host = id;
#endif
}
uint32_t aac_dec_last_mark(void) {
#ifdef __arm__
    return watchdog_hw->scratch[0];
#else
    return mark_host;
#endif
}
static uint32_t init_us;
uint32_t aac_dec_init_us(void) { return init_us; }
static uint32_t stack_used;
uint32_t aac_dec_stack_used(void) { return stack_used; }
static void stack_measure(void) {
#ifdef __arm__
    uint32_t i = 0;
    while (i < BIG_STACK_BYTES && big_stack[i] == 0xA5) i++;
    stack_used = BIG_STACK_BYTES - i;
#endif
}

static int rate_index(uint32_t r) {
    static const uint32_t t[] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350};
    for (int i = 0; i < 13; i++) if (t[i] == r) return i;
    return -1;
}

static struct { uint32_t rate; int ch; bool ok; } ij;

static void init_job(void) {
    aac_dec_mark(0x101);
    ij.ok = false;
    int sr = rate_index(ij.rate);
    if (sr < 0 || ij.ch < 1 || ij.ch > 2) return;
    memset(&avctx, 0, sizeof avctx);
    avctx.codec = &ff_aac_fixed_decoder.p;
    priv = calloc(1, ff_aac_fixed_decoder.priv_data_size);
    if (!priv) return;
    avctx.priv_data = priv;
    avctx.sample_rate = (int)ij.rate;
    avctx.ch_layout.nb_channels = ij.ch;
    // AudioSpecificConfig: object type 2 (AAC-LC), frequency index, channel configuration
    memset(asc_buf, 0, sizeof asc_buf);
    asc_buf[0] = (uint8_t)((2 << 3) | (sr >> 1));
    asc_buf[1] = (uint8_t)(((sr & 1) << 7) | (ij.ch << 3));
    avctx.extradata = asc_buf;
    avctx.extradata_size = 2;
    aac_dec_mark(0x102);
    int ir = ff_aac_fixed_decoder.init(&avctx);
    aac_dec_mark(0x103);
    if (ir < 0) {
        free(priv);
        priv = NULL;
        return;
    }
    ready = true;
    ij.ok = true;
}

bool aac_dec_init(uint32_t sample_rate, int channels) {
    aac_dec_close();
    ij.rate = sample_rate;
    ij.ch = channels;
#ifdef __arm__
    memset(big_stack, 0xA5, BIG_STACK_BYTES);  // for measuring stack usage
    uint32_t t0 = time_us_32();
#endif
    run_on_big_stack(init_job);
#ifdef __arm__
    init_us = time_us_32() - t0;
    stack_measure();
#endif
    aac_dec_mark(0x104);
    return ij.ok;
}

static void close_job(void) {
    if (ready && ff_aac_fixed_decoder.close) ff_aac_fixed_decoder.close(&avctx);
    free(priv);
    priv = NULL;
    ready = false;
}

void aac_dec_close(void) {
    if (ready) run_on_big_stack(close_job);
}

static struct { const uint8_t *raw; uint32_t len; int16_t *out; int max; int ret; } dj;

static void decode_job(void) {
    aac_dec_mark(0x201);
    memcpy(pkt_buf, dj.raw, dj.len);
    memset(pkt_buf + dj.len, 0, PAD);
    AVPacket pkt;
    memset(&pkt, 0, sizeof pkt);
    pkt.data = pkt_buf;
    pkt.size = (int)dj.len;
    AVFrame frame;
    memset(&frame, 0, sizeof frame);
    int got = 0;
    int r = ff_aac_fixed_decoder.cb.decode(&avctx, &frame, &got, &pkt);
    if (r < 0) { dj.ret = r; return; }
    if (!got) { dj.ret = 0; return; }
    int n = frame.nb_samples;
    if (n > dj.max) n = dj.max;
    int ch = avctx.ch_layout.nb_channels;
    const int32_t *l = (const int32_t *)frame.extended_data[0];
    const int32_t *rch = ch > 1 ? (const int32_t *)frame.extended_data[1] : l;
    for (int i = 0; i < n; i++) {
        dj.out[i * 2] = (int16_t)(l[i] >> 16);  // S32P → int16: upper 16 bits (as swresample does)
        dj.out[i * 2 + 1] = (int16_t)(rch[i] >> 16);
    }
    dj.ret = n;
    aac_dec_mark(0x202);
}

int aac_dec_decode(const uint8_t *raw, uint32_t len, int16_t *out, int max_frames) {
    if (!ready || len == 0 || len > 2048) return -1;
    dj.raw = raw; dj.len = len; dj.out = out; dj.max = max_frames; dj.ret = -1;
    run_on_big_stack(decode_job);
    return dj.ret;
}

uint32_t aac_dec_heap_bytes(void) { return aac_shim_heap_bytes() + (priv ? (uint32_t)ff_aac_fixed_decoder.priv_data_size : 0); }
