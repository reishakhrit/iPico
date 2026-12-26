// Media packets: SBC and AAC decoding into audio_out, and the metrics of the STAT lines.
#include "a2dp_internal.h"

#include <string.h>

#include "aac_dec.h"
#include "aac_latm.h"
#include "audio_out.h"
#include "log.h"
#include "pico/time.h"
#include "rec.h"

bool aac_active;           // AAC decoder started
uint32_t aac_rate, aac_ch;
uint32_t aac_frames_ok, aac_frames_err, aac_wrap_err, aac_frames_zero, aac_dbg_n;
static int16_t aac_pcm[1024 * 2];

static btstack_sbc_decoder_bluedroid_t decoder_ctx;
static const btstack_sbc_decoder_t *decoder;
bool decoder_ready;
uint32_t media_packets, media_bytes, pcm_blocks;
// Period metrics (a2dp_stat_print prints and zeros)
static struct {
    uint32_t pkts, bytes, lost, slow50, frames;         // packets, bytes, lost by RTP numbers, pauses > 50 ms, SBC frames
    uint64_t int_sum_us; uint32_t int_max_us, int_n;    // gaps between packets
    uint64_t dec_sum_us; uint32_t dec_max_us, dec_n;    // decoder time per packet
    uint32_t sz_max, sz_600, sz_800, sz_1000;            // sizes of AAC packets (diagnostics of the bitrate ceiling)
} st;
a2dp_tot_t tot;
static uint16_t last_seq;
bool have_seq;
static uint32_t last_arr_us;

// The decoder outputs PCM frames (up to 128 frames per SBC frame) — into the output ring buffer.
static void pcm_cb(int16_t *data, int num_audio_frames, int num_channels, int sample_rate, void *ctx) {
    (void)ctx;
    pcm_blocks++;
    audio_out_push(data, (uint32_t)num_audio_frames, num_channels, (uint32_t)sample_rate);
}

void decoder_start(void) {
    decoder = btstack_sbc_decoder_bluedroid_init_instance(&decoder_ctx);
    decoder->configure(&decoder_ctx, SBC_MODE_STANDARD, pcm_cb, NULL);
    decoder_ready = true;
}

// Radio metrics (RTP number, intervals) — common for SBC and AAC
static void metrics_in(const uint8_t *packet, uint16_t size, uint32_t frames, uint32_t t0) {
    uint16_t seq = (uint16_t)((packet[2] << 8) | packet[3]);
    if (have_seq) {
        uint16_t gap = (uint16_t)(seq - last_seq - 1u);
        if (gap > 0 && gap < 1000) {
            st.lost += gap;
            tot.lost += gap;
        }
        uint32_t iv = t0 - last_arr_us;
        if (iv > tot.max_gap_us) tot.max_gap_us = iv;
        if (iv > 50000) tot.slow50++;
        st.int_sum_us += iv;
        st.int_n++;
        if (iv > st.int_max_us) st.int_max_us = iv;
        if (iv > 50000) st.slow50++;
    }
    have_seq = true;
    last_seq = seq;
    last_arr_us = t0;
    st.pkts++;
    tot.pkts++;
    st.bytes += size;
    st.frames += frames;
}

static void metrics_out(uint32_t t0) {
    uint32_t dt = time_us_32() - t0;
    st.dec_sum_us += dt;
    st.dec_n++;
    if (dt > st.dec_max_us) st.dec_max_us = dt;
}

// AAC packet: 12 bytes RTP + LATM (frame length, then the raw AAC-LC frame)
static void aac_media(uint8_t *packet, uint16_t size) {
    if (!aac_active || size <= 13) return;
    media_packets++;
    media_bytes += size;
    if (size > st.sz_max) st.sz_max = size;
    if (size > 600) st.sz_600++;
    if (size > 800) st.sz_800++;
    if (size > 1000) st.sz_1000++;
    uint32_t t0 = time_us_32();
    metrics_in(packet, size, 1, t0);
    const uint8_t *raw;
    uint32_t rlen;
    if (!aac_latm_from_rtp(packet, size, &raw, &rlen)) {
        aac_wrap_err++;
    } else {
        rec_pkt(rlen, raw);  // recorder: frame that is going to the decoder now
        int n = aac_dec_decode(raw, rlen, aac_pcm, 1024);
        aac_dec_mark(0x202);  // decoder returns control
        if (aac_dbg_n < 4) {  // diagnostics: first stream packets (size, frame, decoder response)
            aac_dbg_n++;
            log_line("AACDBG packet %lu bytes, frame %lu bytes, decoder response %d, header: %02X %02X %02X %02X %02X %02X %02X %02X | %02X %02X %02X %02X %02X %02X %02X %02X",
                     (unsigned long)size, (unsigned long)rlen, n, packet[0], packet[1], packet[2], packet[3], packet[4], packet[5], packet[6],
                     packet[7], raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6], raw[7]);
        }
        if (n == 0) aac_frames_zero++;
        if (n > 0) {
            audio_out_push(aac_pcm, (uint32_t)n, 2, aac_rate);  // mono is duplicated by the decoder into both channels
            aac_dec_mark(0x203);  // PCM recorded in ring buffer
            pcm_blocks++;
            aac_frames_ok++;
        } else if (n < 0) {
            aac_frames_err++;
        }
    }
    metrics_out(t0);
}

// Media packet: SBC — 12 bytes RTP + 1 byte SBC header + SBC frames; AAC — see aac_media
void media_handler(uint8_t seid, uint8_t *packet, uint16_t size) {
    if (seid == aac_seid) {
        aac_media(packet, size);
        return;
    }
    if (!decoder_ready || size <= 13) return;
    media_packets++;
    media_bytes += size;
    uint32_t t0 = time_us_32();
    metrics_in(packet, size, packet[12] & 0x0F, t0);
    decoder->decode_signed_16(&decoder_ctx, 0, packet + 13, (uint16_t)(size - 13));
    metrics_out(t0);
}

// 60 s summary (IPICO-161, level 1): the same counters as the 10 s STAT lines, summed over six periods.
static struct { uint32_t periods, pkts, lost, slow50, max_gap_us, underruns, overruns, frames_lost; } sum60;
static uint32_t last_under, last_over;  // cumulative audio counters at the previous summary period

void a2dp_stat_print(uint32_t period_us, uint32_t loop_n, uint32_t loop_avg_us, uint32_t loop_max_us, uint32_t loop_slow) {
    if (st.pkts == 0 && loop_n == 0) return;
    sum60.pkts += st.pkts;
    sum60.lost += st.lost;
    sum60.slow50 += st.slow50;
    if (st.int_max_us > sum60.max_gap_us) sum60.max_gap_us = st.int_max_us;
    uint32_t under, over, frames_lost;
    audio_out_fault_counts(&under, &over, &frames_lost);  // before the audio period is reset (main.c order)
    // The counters are cumulative, but "pat off" resets them mid-period: a value below the last one means a reset.
    sum60.underruns += under >= last_under ? under - last_under : under;
    sum60.overruns += over >= last_over ? over - last_over : over;
    sum60.frames_lost += frames_lost;
    last_under = under;
    last_over = over;
    if (++sum60.periods == 6) {
        log_line("STAT summary 60 s: packets=%lu lost=%lu pauses>50 ms=%lu longest-gap=%lu ms underruns=%lu overruns=%lu frames-lost=%lu",
                 (unsigned long)sum60.pkts, (unsigned long)sum60.lost, (unsigned long)sum60.slow50,
                 (unsigned long)(sum60.max_gap_us / 1000u), (unsigned long)sum60.underruns, (unsigned long)sum60.overruns,
                 (unsigned long)sum60.frames_lost);
        memset(&sum60, 0, sizeof(sum60));
    }
    uint32_t per = period_us ? period_us : 1;
    uint32_t dec_avg = st.dec_n ? (uint32_t)(st.dec_sum_us / st.dec_n) : 0;
    uint32_t int_avg = st.int_n ? (uint32_t)(st.int_sum_us / st.int_n) : 0;
    log_line("STAT radio (%s): packets=%lu (%.1f/s) lost=%lu interval-us avg=%lu max=%lu pauses>50 ms=%lu frames per packet=%.1f bytes per s=%lu",
             a2dp_codec_name(), (unsigned long)st.pkts, st.pkts * 1e6 / per, (unsigned long)st.lost, (unsigned long)int_avg,
             (unsigned long)st.int_max_us, (unsigned long)st.slow50, st.pkts ? (double)st.frames / st.pkts : 0.0,
             (unsigned long)((uint64_t)st.bytes * 1000000u / per));
    log_line("STAT total since stream start (%lu s): packets=%lu lost=%lu (%.3f%%) pauses>50 ms=%lu longest-pause=%lu ms",
             (unsigned long)((to_ms_since_boot(get_absolute_time()) - tot.start_ms) / 1000u), (unsigned long)tot.pkts,
             (unsigned long)tot.lost, tot.pkts + tot.lost ? tot.lost * 100.0 / (tot.pkts + tot.lost) : 0.0,
             (unsigned long)tot.slow50, (unsigned long)(tot.max_gap_us / 1000u));
    if (active_codec == CODEC_AAC) {
        log_line("STAT AAC decoder: per-packet-us avg=%lu max=%lu load=%.1f%% frames-ok=%lu errors=%lu packing-errors=%lu zeros=%lu",
                 (unsigned long)dec_avg, (unsigned long)st.dec_max_us, st.dec_sum_us * 100.0 / per, (unsigned long)aac_frames_ok,
                 (unsigned long)aac_frames_err, (unsigned long)aac_wrap_err, (unsigned long)aac_frames_zero);
    } else {
        log_line("STAT SBC decoder: per-packet-us avg=%lu max=%lu load=%.1f%% bad-frames=%d zeros=%d good=%d",
                 (unsigned long)dec_avg, (unsigned long)st.dec_max_us, st.dec_sum_us * 100.0 / per, decoder_ctx.bad_frames_nr,
                 decoder_ctx.zero_frames_nr, decoder_ctx.good_frames_nr);
    }
    log_line("STAT loop: passes=%lu avg-us=%lu max-us=%lu pauses>20 ms=%lu", (unsigned long)loop_n,
             (unsigned long)loop_avg_us, (unsigned long)loop_max_us, (unsigned long)loop_slow);
    if (active_codec == CODEC_AAC)
        log_line("STAT AAC packet sizes: max=%lu bytes, >600=%lu, >800=%lu, >1000=%lu", (unsigned long)st.sz_max, (unsigned long)st.sz_600,
                 (unsigned long)st.sz_800, (unsigned long)st.sz_1000);
    memset(&st, 0, sizeof(st));
}
