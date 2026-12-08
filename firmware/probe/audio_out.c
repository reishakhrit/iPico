#include "audio_out.h"

#include <math.h>
#include <stdio.h>

#include "anomaly.h"
#include "audio_ring.h"
#include "gain.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "log.h"
#include "pico/binary_info.h"
#include "pico/time.h"

#include "i2s_out.pio.h"  // Generated from i2s_out.pio

#define I2S_DATA_PIN 9
#define I2S_BCK_PIN 10    // LRCK = 11
#define AMP_PIN 22        // MUTE on Pico Audio Pack board

// DMA reads the ring buffer without going beyond its boundaries: it must be aligned to the size of the ring buffer.
static audio_ring_t ring __attribute__((aligned(AUDIO_RING_FRAMES * 4)));
static PIO pio_i2s;
static uint sm;
static int dma_ch = -1;
static uint32_t cur_rate;
static uint32_t last_servo_ms;
static bool ready;
static uint32_t tone_hz;
static bool pattern_mode;
static float tone_phase;

bool audio_out_init(void) {
    bi_decl(bi_3pins_with_names(I2S_DATA_PIN, "I2S DATA", I2S_BCK_PIN, "I2S BCK", I2S_BCK_PIN + 1, "I2S LRCK"));
    audio_ring_init(&ring);
    pio_i2s = pio0;
    int s = pio_claim_unused_sm(pio_i2s, false);
    if (s < 0) {
        pio_i2s = pio1;
        s = pio_claim_unused_sm(pio_i2s, false);
    }
    if (s < 0) {
        log_line("MARK AUDIO error: no free PIO state machine");
        return false;
    }
    sm = (uint)s;
    if (!pio_can_add_program(pio_i2s, &i2s_out_program)) {
        log_line("MARK AUDIO error: no room for PIO program");
        return false;
    }
    uint offset = pio_add_program(pio_i2s, &i2s_out_program);
    i2s_out_program_init(pio_i2s, sm, offset, I2S_DATA_PIN, I2S_BCK_PIN);
    cur_rate = 44100;
    i2s_out_set_rate(pio_i2s, sm, cur_rate);

    dma_ch = dma_claim_unused_channel(false);
    if (dma_ch < 0) {
        log_line("MARK AUDIO error: no free DMA channel");
        return false;
    }
    dma_channel_config c = dma_channel_get_default_config((uint)dma_ch);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);
    channel_config_set_ring(&c, false, 15);  // read cyclically in 32 KB (8192 words)
    channel_config_set_dreq(&c, pio_get_dreq(pio_i2s, sm, true));
    dma_channel_configure((uint)dma_ch, &c, &pio_i2s->txf[sm], ring.buf, dma_encode_endless_transfer_count(), true);
    pio_sm_set_enabled(pio_i2s, sm, true);
    ready = true;
    log_line("MARK AUDIO I2S started: DATA=GP%d BCK=GP%d LRCK=GP%d, %lu Hz, ring %u frames", I2S_DATA_PIN, I2S_BCK_PIN,
             I2S_BCK_PIN + 1, (unsigned long)cur_rate, AUDIO_RING_FRAMES);
    return true;
}

static uint32_t dma_pos(void) {
    uint32_t addr = dma_channel_hw_addr((uint)dma_ch)->read_addr;
    return ((addr - (uint32_t)ring.buf) >> 2) & (AUDIO_RING_FRAMES - 1);
}

static void apply_rate(float adj) {
    // + = output faster = divisor less
    float div = (float)clock_get_hz(clk_sys) / ((float)cur_rate * 64.0f) * (1.0f - adj);
    pio_sm_set_clkdiv(pio_i2s, sm, div);
}

static anomaly_t anom;  // buffer anomaly lines (IPICO-125); checked in the main loop, no timer of its own

void audio_out_task(void) {
    if (!ready || pattern_mode) return;
    audio_ring_update(&ring, dma_pos());
    // once per 100 ms smoothly adjust the output frequency to the phone's frequency (instead of dropping frames, which causes crackle)
    uint32_t now = to_ms_since_boot(get_absolute_time());
    {
        uint32_t u, v, lf;
        anomaly_out_t o;
        audio_out_fault_counts(&u, &v, &lf);
        if (anomaly_step(&anom, u, v, now, &o))
            log_line("MARK AUDIO buffer anomaly: underruns=%lu overruns=%lu since the last line, held back=%lu",
                     (unsigned long)o.under, (unsigned long)o.over, (unsigned long)o.suppressed);
    }
    if (!tone_hz && (now - last_servo_ms) >= 100) {
        last_servo_ms = now;
        apply_rate(audio_ring_servo(&ring));
    }
    if (tone_hz) {  // Test sinus: keep frames in the ring
        int16_t blk[128 * 2];
        while (audio_ring_level(&ring) < (int32_t)AUDIO_RING_TARGET) {
            float step = (float)tone_hz / (float)cur_rate;
            for (int i = 0; i < 128; i++) {
                int16_t v = (int16_t)(12000.0f * sinf(6.2831853f * tone_phase));
                tone_phase += step;
                if (tone_phase >= 1.0f) tone_phase -= 1.0f;
                blk[i * 2] = v;
                blk[i * 2 + 1] = v;
            }
            audio_ring_push(&ring, blk, 128, 2);
        }
    }
}

void audio_out_pattern(bool on, uint32_t word) {
    if (on) {
        tone_hz = 0;
        pattern_mode = true;
        for (uint32_t i = 0; i < AUDIO_RING_FRAMES; i++) ring.buf[i] = word;
        log_line("CMD ok pat: ring = 0x%08lX, ring logic disabled", (unsigned long)word);
    } else {
        pattern_mode = false;
        audio_ring_init(&ring);
        log_line("CMD ok pat off");
    }
}

void audio_out_adj_freeze(bool on, int ppm) {
    audio_ring_freeze(on, (float)ppm * 1e-6f);
    if (on) log_line("CMD ok adjfreeze=on, permanent correction %d ppm", ppm);
    else log_line("CMD ok adjfreeze=off (normal adjustment)");
}

void audio_out_tone(uint32_t hz) {
    tone_hz = hz;
    if (hz == 0) audio_ring_stop(&ring);
    log_line("CMD ok tone=%lu Hz", (unsigned long)hz);
}

void audio_out_push(const int16_t *pcm, uint32_t frames, int channels, uint32_t rate_hz) {
    if (!ready || tone_hz || pattern_mode) return;
    if (rate_hz && rate_hz != cur_rate) {
        cur_rate = rate_hz;
        audio_ring_flush(&ring);  // Frequency change: old frames of a different frequency must not play
        apply_rate(ring.adj);
        log_line("MARK AUDIO frequency %lu Hz", (unsigned long)cur_rate);
    }
    audio_ring_update(&ring, dma_pos());
    audio_ring_push(&ring, pcm, frames, channels);
}

void audio_out_stop(void) {
    if (!ready) return;
    audio_ring_stop(&ring);
}

// Makeup gain (IPICO-130), off by default. The phone's own volume lowers the level of the A2DP stream. When the phone
// volume p (permille, 0..1000) is below MAKEUP_REF_PERMILLE, the gain is raised by REF/p, up to 4x (gain.c).
// The gain is kept in Q8 (256 = 1x) and multiplied with the user volume: g = user * (REF/p), clamped to 0..1024.
#define MAKEUP_REF_PERMILLE 800   // reference level in permille. PLACEHOLDER: 80 % or 100 % is still open in IPICO-130
static uint32_t user_g = 256;     // user volume in Q8 (percent * 256 / 100), as before
#if PROBE_MAKEUP_GAIN
static bool makeup_on;            // console: vol auto on|off (default off)
#endif
static int phone_permille = -1;   // the phone's volume (AMS), -1 — not known

static void apply_volume(void) {
#if PROBE_MAKEUP_GAIN
    uint32_t makeup = makeup_on ? makeup_gain_q8(phone_permille, MAKEUP_REF_PERMILLE) : GAIN_UNITY;
    ring.volume = combine_gain_q8(user_g, makeup);
#else
    ring.volume = user_g;  // no makeup in this build: the ring gain is only the user volume (attenuation)
#endif
}

void audio_out_set_volume(uint32_t percent) {
    if (percent > 100) percent = 100;
    user_g = percent * 256 / 100;
    apply_volume();
}

uint32_t audio_out_get_volume(void) { return (user_g * 100 + 128) / 256; }

#if PROBE_MAKEUP_GAIN
void audio_out_set_makeup(bool on) {
    makeup_on = on;
    apply_volume();
}

bool audio_out_get_makeup(void) { return makeup_on; }
#endif

void audio_out_set_phone_volume(int permille) {
    phone_permille = permille > 1000 ? 1000 : permille;
    apply_volume();
}

void audio_out_amp(int mode) {
    if (mode < 0) {
        gpio_deinit(AMP_PIN);  // back to input without pull-up, as after reset
        log_line("CMD ok amp: GP%d released", AMP_PIN);
        return;
    }
    gpio_init(AMP_PIN);
    gpio_set_dir(AMP_PIN, GPIO_OUT);
    gpio_put(AMP_PIN, mode != 0);
    log_line("CMD ok amp: GP%d = %d", AMP_PIN, mode != 0);
}

void audio_out_status(void) {
    log_line("AUDIO peak=%lu tone=%lu ready=%d rate=%lu volume=%lu%% gain=%lu/256 level=%ld active=%d in=%llu underruns=%lu overruns=%lu adjustment=%+.3f%%",
             (unsigned long)ring.peak, (unsigned long)tone_hz, ready, (unsigned long)cur_rate, (unsigned long)audio_out_get_volume(), (unsigned long)ring.volume, (long)audio_ring_level(&ring),
             ring.active, (unsigned long long)ring.frames_in, (unsigned long)ring.underruns,
             (unsigned long)ring.overruns, (double)(ring.adj * 100.0f));
    ring.peak = 0;  // the peak is counted between displays
}

// Sampling of pin levels: a changing signal has a share of ones near half, a 'stuck' one has 0 or 100 %
void audio_out_pins(void) {
    uint32_t ones[3] = {0, 0, 0};
    const int n = 2000;
    for (int i = 0; i < n; i++) {
        ones[0] += gpio_get(I2S_DATA_PIN);
        ones[1] += gpio_get(I2S_BCK_PIN);
        ones[2] += gpio_get(I2S_BCK_PIN + 1);
        busy_wait_us(1);
    }
    uint32_t a0 = dma_channel_hw_addr((uint)dma_ch)->read_addr;
    uint32_t pos0 = ((a0 - (uint32_t)ring.buf) >> 2) & (AUDIO_RING_FRAMES - 1);
    busy_wait_us(500);
    uint32_t a1 = dma_channel_hw_addr((uint)dma_ch)->read_addr;
    log_line("PINS functions GP%d=%d GP%d=%d GP%d=%d (PIO0=6, PIO1=7); ones out of %d: DATA=%lu BCK=%lu LRCK=%lu",
             I2S_DATA_PIN, gpio_get_function(I2S_DATA_PIN), I2S_BCK_PIN, gpio_get_function(I2S_BCK_PIN),
             I2S_BCK_PIN + 1, gpio_get_function(I2S_BCK_PIN + 1), n, (unsigned long)ones[0], (unsigned long)ones[1],
             (unsigned long)ones[2]);
    log_line("PINS ring at read position: %08lX %08lX %08lX %08lX", (unsigned long)ring.buf[(pos0 + 2) & (AUDIO_RING_FRAMES - 1)],
             (unsigned long)ring.buf[(pos0 + 3) & (AUDIO_RING_FRAMES - 1)], (unsigned long)ring.buf[(pos0 + 4) & (AUDIO_RING_FRAMES - 1)],
             (unsigned long)ring.buf[(pos0 + 700) & (AUDIO_RING_FRAMES - 1)]);
    log_line("PINS pio=%d sm=%u pc=%u enabled=%d fifo_tx=%u dma_ reads per 0,5 ms=%lu words clk_sys=%lu Hz",
             pio_i2s == pio0 ? 0 : 1, sm, pio_sm_get_pc(pio_i2s, sm), (int)((pio_i2s->ctrl >> sm) & 1u),
             pio_sm_get_tx_fifo_level(pio_i2s, sm), (unsigned long)((a1 - a0) >> 2), (unsigned long)clock_get_hz(clk_sys));
}

// Is there an external board pull-up on GP22: with a strong external pull-up all three readings are the same,
// on an unused output, reading follows the internal pull-up (without a pull-up — undefined)
void audio_out_probe22(void) {
    gpio_init(AMP_PIN);
    gpio_set_dir(AMP_PIN, GPIO_IN);
    gpio_disable_pulls(AMP_PIN);
    busy_wait_us(200);
    int none = gpio_get(AMP_PIN);
    gpio_pull_up(AMP_PIN);
    busy_wait_us(200);
    int up = gpio_get(AMP_PIN);
    gpio_pull_down(AMP_PIN);
    busy_wait_us(200);
    int down = gpio_get(AMP_PIN);
    gpio_disable_pulls(AMP_PIN);
    gpio_deinit(AMP_PIN);
    log_line("P22 GP%d: no pull=%d, pull-up=%d, pull-down=%d", AMP_PIN, none, up, down);
}

// Free pins (except I2S, GP22, the CYW43 radio and service pins) with no external connection read as “up=1, down=0”.
// Any other reading — something is connected to the pin (pull-up, ground, power, signal).
void audio_out_scan(void) {
    char line[200];
    int n = 0, odd = 0;
    n += snprintf(line + n, sizeof(line) - (size_t)n, "SCAN (up or down):");
    const int pins[] = {2, 3, 4, 5, 6, 7, 8, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 26, 27, 28};
    for (unsigned i = 0; i < sizeof(pins) / sizeof(pins[0]); i++) {
        uint p = (uint)pins[i];
        gpio_init(p);
        gpio_set_dir(p, GPIO_IN);
        gpio_pull_up(p);
        busy_wait_us(300);
        int up = gpio_get(p);
        gpio_pull_down(p);
        busy_wait_us(300);
        int down = gpio_get(p);
        gpio_disable_pulls(p);
        gpio_deinit(p);
        bool ext = !(up == 1 && down == 0);
        if (ext) odd++;
        n += snprintf(line + n, sizeof(line) - (size_t)n, " %u:%d%d%s", p, up, down, ext ? "*" : "");
        if (n > (int)sizeof(line) - 24) {
            log_line("%s", line);
            n = snprintf(line, sizeof(line), "SCAN (continued):");
        }
    }
    log_line("%s", line);
    log_line("SCAN total: pins with external connection: %d (asterisk *); on a correctly fitted board it is only GP22", odd);
}

// Fault counters for the 60 s summary (IPICO-161): underruns and overruns are cumulative, lost frames are the current
// period (the period is reset by audio_out_stat_print, which runs after the summary in main.c).
void audio_out_fault_counts(uint32_t *underruns, uint32_t *overruns, uint32_t *lost_frames) {
    *underruns = ring.underruns;
    *overruns = ring.overruns;
    *lost_frames = ring.lost_frames;
}

void audio_out_stat_print(void) {
    if (!ring.active && ring.lvl_min == INT32_MAX) return;
    log_line("STAT ring: level=[%ld..%ld] adjustment=%+.3f%% underruns=%lu overruns=%lu frames-lost=%lu jumps>%lu=%lu peak=%lu frequency=%lu",
             (long)(ring.lvl_min == INT32_MAX ? 0 : ring.lvl_min), (long)(ring.lvl_max == INT32_MIN ? 0 : ring.lvl_max),
             (double)(ring.adj * 100.0f), (unsigned long)ring.underruns, (unsigned long)ring.overruns,
             (unsigned long)ring.lost_frames, (unsigned long)ring.jump_thr, (unsigned long)ring.jumps,
             (unsigned long)ring.peak, (unsigned long)cur_rate);
    // jump threshold — half of the previous period's peak (not less than 1000), so that the metric does not depend on the volume
    uint32_t thr = ring.peak / 2;
    ring.jump_thr = thr < 1000 ? 1000 : thr;
    audio_ring_period_reset(&ring);
}
