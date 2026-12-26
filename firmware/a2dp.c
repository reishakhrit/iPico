#include "a2dp.h"
#include "rec.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "aac_dec.h"
#include "aac_latm.h"
#include "audio_out.h"
#include "bt.h"
#include "bt_codes.h"
#include "btstack.h"
#include "log.h"
#include "hardware/watchdog.h"
#include "pico/time.h"

#ifndef PROBE_BT_NAME
#define PROBE_BT_NAME "MINI iPod"
#endif

// Device class: Audio + Rendering services, main class Audio/Video, subclass Loudspeaker.
// There is no telephony in the class (see the project memory bt-no-handsfree).
#define COD_AUDIO_SPEAKER 0x240414

static uint8_t sdp_sink_record[150];

#if PROBE_AVRCP_ABSVOL
// AVRCP target with absolute volume (IPICO-130, build 0.9 test). After the phone connects over AVRCP we ask it for
// ABS_VOLUME_TARGET_PERCENT (80 % = 102 of 127). iOS behaviour is not confirmed: this is a bench experiment.
// Connection events come to the general handler; volume events to the target handler (BTstack avrcp.c, avrcp_target.c).
#include "abs_volume.h"
static uint8_t sdp_avrcp_target_record[150];
static uint16_t avrcp_cid;  // the phone's AVRCP connection, 0 — none

static void avrcp_general_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != HCI_EVENT_AVRCP_META) return;
    switch (hci_event_avrcp_meta_get_subevent_code(packet)) {
        case AVRCP_SUBEVENT_CONNECTION_ESTABLISHED: {
            uint8_t status = avrcp_subevent_connection_established_get_status(packet);
            uint16_t cid = avrcp_subevent_connection_established_get_avrcp_cid(packet);
            if (status != ERROR_CODE_SUCCESS) {
                log_line("MARK AVRCP connection failed: status 0x%02X (%s)", status, bt_status_name(status));
                break;
            }
            avrcp_cid = cid;
            uint8_t abs = abs_volume_from_percent(ABS_VOLUME_TARGET_PERCENT);
            uint8_t s_event = avrcp_target_support_event(cid, AVRCP_NOTIFICATION_EVENT_VOLUME_CHANGED);
            uint8_t s_vol = avrcp_target_volume_changed(cid, abs);
            log_line("MARK AVRCP connected cid 0x%04X: volume event support status 0x%02X (%s), set absolute volume %u of 127 (%u %%) status 0x%02X (%s)",
                     cid, s_event, bt_status_name(s_event), abs, ABS_VOLUME_TARGET_PERCENT, s_vol, bt_status_name(s_vol));
            break;
        }
        case AVRCP_SUBEVENT_CONNECTION_RELEASED:
            log_line("MARK AVRCP released cid 0x%04X", avrcp_subevent_connection_released_get_avrcp_cid(packet));
            avrcp_cid = 0;
            break;
        default:
            break;
    }
}

static void avrcp_target_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != HCI_EVENT_AVRCP_META) return;
    uint8_t sub = hci_event_avrcp_meta_get_subevent_code(packet);
    if (sub == AVRCP_SUBEVENT_NOTIFICATION_VOLUME_CHANGED) {  // the phone sent Set Absolute Volume (BTstack has answered it)
        uint8_t vol = avrcp_subevent_notification_volume_changed_get_absolute_volume(packet);
        log_line("MARK AVRCP phone set absolute volume %u of 127 (%u permille)", vol, (unsigned)vol * 1000u / 127u);
    } else if (sub == AVRCP_SUBEVENT_NOTIFICATION_STATE) {  // the phone registered or removed a notification
        uint8_t ns = avrcp_subevent_notification_state_get_status(packet);
        log_line("MARK AVRCP phone notification event %u %s (status 0x%02X %s)",
                 avrcp_subevent_notification_state_get_event_id(packet),
                 avrcp_subevent_notification_state_get_enabled(packet) ? "registered" : "removed", ns, bt_status_name(ns));
    } else {
        log_line("MARK AVRCP target event 0x%02X", sub);
    }
}
#endif
static bool trace_on = false;  // codec selection diagnostics: print AVDTP signaling (trace on|off command)

// HCI packet receiver: from ACL packets we select AVDTP signaling (dynamic L2CAP channel, header: transaction, packet type, type
// messages, then the signal number 1..0x0D) and print to the log. RTP media packets are filtered out by signal number and length.
static void trace_reset(void) {}
static void trace_message(int level, const char *format, va_list argptr) { (void)level; (void)format; (void)argptr; }
static void trace_packet(uint8_t packet_type, uint8_t in, uint8_t *p, uint16_t len) {
    if (!trace_on || packet_type != HCI_ACL_DATA_PACKET || len < 10) return;
    uint16_t cid = (uint16_t)(p[6] | (p[7] << 8));
    if (cid < 0x40) return;
    const uint8_t *d = p + 8;
    uint16_t dl = (uint16_t)(len - 8);
    if (dl < 2 || dl > 56) return;
    uint8_t sig = d[1] & 0x3F;
    if (sig < 1 || sig > 0x0D) return;
    static const char *mt[] = {"request", "?", "reply", "refusal"};
    char hex[3 * 28 + 1];
    uint16_t n = dl > 28 ? 28 : dl, o = 0;
    for (uint16_t i = 0; i < n; i++) o += (uint16_t)snprintf(hex + o, sizeof(hex) - o, "%02X ", d[i]);
    log_line("TRACE AVDTP %s cid=0x%04X %s signal=%u: %s", in ? "from-phone" : "to-phone", cid, mt[d[0] & 3], sig, hex);
}
static const hci_dump_t trace_impl = {.reset = trace_reset, .log_packet = trace_packet, .log_message = trace_message};
void a2dp_set_trace(bool on) { trace_on = on; }
static bool ep_ready;  // A2DP launched (a2dp_start executed)
// accepts any SBC parameters (frequencies, channel modes, blocks, subbands), bitpool 2–53
static uint8_t sbc_capabilities[] = {0xFF, 0xFF, 2, 53};
static uint8_t sbc_configuration[4];

// AAC-LC (FFmpeg decoder, see docs/aac.md). Information element of the A2DP codec (6 bytes):
//  [0] object types: 0x80 MPEG-2 AAC LC, 0x40 MPEG-4 AAC LC (bit 0 — DRC, not used)
//  [1] frequencies, bit 0 = 44100;  [2] bit 7 = 48000, bits 3..2: 0x08 — 1 channel, 0x04 — 2 channels
//  [3..5] VBR (bit 7) and maximum bitrate (23 bits): 0x04E200 = 320000 bits per second
// phone endpoint capabilities (source) are collected when we connect (BTstack explicit codec selection mode)
static struct {
    bool have_aac, have_sbc;
    uint8_t aac_seid, aac_obj, aac_ch, aac_vbr;
    uint32_t aac_freq, aac_bitrate;
    uint8_t sbc_seid, sbc_freq, sbc_ch, sbc_block, sbc_sub, sbc_alloc, sbc_maxbp, sbc_minbp;
} rcap;
static bool last_cfg_aac;  // the last stream setting was AAC (to fall back to SBC on failure)
void a2dp_note_watchdog(uint32_t mark);
static bool aac_explicit;  // AAC requested by the console command (aac on, aacbr, aacvbr, aacfs): on refusal we do not fall back to SBC silently, but report an error.
static bool force_sbc;     // after an AAC failure (phone refused, decoder did not start), until reboot or `aac on`, we take only SBC

static uint8_t aac_capabilities[6] = {0xC0, 0x01, 0x8C, 0x84, 0xE2, 0x00};
static uint8_t aac_configuration[6];
static avdtp_stream_endpoint_t *aac_ep;
static uint8_t aac_seid = 0xFF;
#ifndef PROBE_AAC_DEFAULT
#define PROBE_AAC_DEFAULT 1  // AAC is offered and selected when the phone supports it; if it fails, it falls back to SBC (see docs/aac.md)
#endif
static bool aac_enabled = PROBE_AAC_DEFAULT;   // whether to offer AAC to the phone (aac on|off command; for comparison with SBC)
static int aac_pending = -1;      // deferred switch (applied after the A2DP link is torn down)
static bool aac_active;           // AAC decoder started
static uint32_t aac_rate, aac_ch;
static uint32_t aac_br_override = 0xFFFFFFFFu;  // 0xFFFFFFFF — take the value offered by the phone
static int aac_obj_override = 0;                 // 0 — as before (MPEG-2 LC, if offered), 1 — MPEG-2 LC, 2 — MPEG-4 LC (experiment: aacobj command)
static int aac_vbr_override = 0;                 // 0 — CBR (up to 320 kbit/s, measured 03.12.2026); -1 — as the phone proposes (VBR, ceiling ≈230); 1 — VBR forced
static uint32_t aac_fs_override = 0;             // 0 — auto (44100, otherwise 48000), otherwise forced
static uint32_t aac_frames_ok, aac_frames_err, aac_wrap_err, aac_frames_zero, aac_dbg_n;
typedef enum { CODEC_NONE, CODEC_SBC, CODEC_AAC } codec_t;
static codec_t active_codec = CODEC_NONE;
static int16_t aac_pcm[1024 * 2];

static btstack_sbc_decoder_bluedroid_t decoder_ctx;
static const btstack_sbc_decoder_t *decoder;
static bool decoder_ready;
static btstack_packet_callback_registration_t hci_cb;

static uint16_t a2dp_cid;
static uint32_t rate_hz;
static uint8_t channels;
static const char *stream_state = "no connection";
static uint32_t media_packets, media_bytes, pcm_blocks;
// Period metrics (a2dp_stat_print prints and zeros)
static struct {
    uint32_t pkts, bytes, lost, slow50, frames;         // packets, bytes, lost by RTP numbers, pauses > 50 ms, SBC frames
    uint64_t int_sum_us; uint32_t int_max_us, int_n;    // gaps between packets
    uint64_t dec_sum_us; uint32_t dec_max_us, dec_n;    // decoder time per packet
    uint32_t sz_max, sz_600, sz_800, sz_1000;            // sizes of AAC packets (diagnostics of the bitrate ceiling)
} st;
// Cumulative from the start of the stream (unlike st, it is not reset every 10 s)
static struct {
    uint32_t pkts, lost, slow50, max_gap_us;
    uint32_t start_ms;
} tot;
static uint16_t last_seq;
static bool have_seq;
static uint32_t last_arr_us;
static bool bt_working;        // Bluetooth launched (HCI_STATE_WORKING)
// The device of the A2DP signaling link (IPICO-203): only the phone found by AMS may keep it, incoming links included.
static bool sig_up;
static hci_con_handle_t sig_con;
static bd_addr_t sig_addr;
static uint32_t next_try_ms;   // Next time to try connecting to the phone on our own
static uint32_t tries;

// The decoder outputs PCM frames (up to 128 frames per SBC frame) — into the output ring buffer.
static void pcm_cb(int16_t *data, int num_audio_frames, int num_channels, int sample_rate, void *ctx) {
    (void)ctx;
    pcm_blocks++;
    audio_out_push(data, (uint32_t)num_audio_frames, num_channels, (uint32_t)sample_rate);
}

static void decoder_start(void) {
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
static void media_handler(uint8_t seid, uint8_t *packet, uint16_t size) {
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

static void apply_aac(bool on) {
    aac_enabled = on;
    if (on && !aac_ep) {
        aac_ep = a2dp_sink_create_stream_endpoint(AVDTP_AUDIO, AVDTP_CODEC_MPEG_2_4_AAC, aac_capabilities, sizeof(aac_capabilities),
                                                 aac_configuration, sizeof(aac_configuration));
        aac_seid = aac_ep ? avdtp_local_seid(aac_ep) : 0xFF;
        log_line(aac_ep ? "MARK A2DP AAC offered to phone (seid %u)" : "MARK A2DP AAC: Endpoint not created", aac_seid);
    } else if (!on && aac_ep) {
        a2dp_sink_finalize_stream_endpoint(aac_ep);
        aac_ep = NULL;
        aac_seid = 0xFF;
        log_line("MARK A2DP AAC disabled: phone is offered SBC only");
    }
}

// Safety for the trip: if the watchdog fired while the AAC code was running (labels 0x1xx/0x2xx), play over SBC until power is turned off
void a2dp_note_watchdog(uint32_t mark) {
    uint32_t hi = mark >> 8;
    if (hi == 1 || hi == 2) {
        force_sbc = true;
        log_line("MARK A2DP reset to AAC (label 0x%lX): only SBC until power is turned off", (unsigned long)mark);
    }
}

void a2dp_set_aac_obj(int v) { aac_obj_override = v; a2dp_set_aac(true); }
void a2dp_set_aac_vbr(int v) { aac_vbr_override = v; a2dp_set_aac(true); }
void a2dp_set_aac_fs(uint32_t hz) { aac_fs_override = hz; a2dp_set_aac(true); }

void a2dp_set_aac_bitrate(uint32_t bps) {
    aac_br_override = bps;
    a2dp_set_aac(true);  // a new connection will apply the bitrate
}

void a2dp_set_aac(bool on) {
    aac_explicit = on;  // user command
    if (on) force_sbc = false;
    if (!ep_ready) {  // before A2DP starts — only remember (startup script)
        aac_enabled = on;
        return;
    }
    if (a2dp_cid != 0) {  // the setting can be changed only with a new connection: disconnect; it is applied after the disconnect.
        aac_pending = on ? 1 : 0;
        a2dp_sink_disconnect(a2dp_cid);
        log_line("MARK A2DP AAC switch %s: disconnecting, the phone will reconnect by itself", on ? "on" : "off");
    } else {
        apply_aac(on);
    }
}

// Self-test on the bench: starts the AAC decoder with an extended watchdog timer, measures time, stack and memory
void a2dp_aac_selftest(void) {
    if (aac_active) {
        log_line("CMD error: aactest - AAC stream in progress");
        return;
    }
    watchdog_enable(30000, true);
    uint32_t t0 = time_us_32();
    bool ok = aac_dec_init(44100, 2);
    uint32_t dt = time_us_32() - t0;
    log_line("CMD ok aactest: init %s in %lu ms; stack used %lu of 24576 bytes; decoder memory %lu bytes; mark=0x%lX",
             ok ? "passed" : "Failed", (unsigned long)(dt / 1000), (unsigned long)aac_dec_stack_used(),
             (unsigned long)aac_dec_heap_bytes(), (unsigned long)aac_dec_last_mark());
    aac_dec_close();
    watchdog_enable(3000, true);
}

const char *a2dp_codec_name(void) {
    return active_codec == CODEC_AAC ? "AAC" : active_codec == CODEC_SBC ? "SBC" : "no";
}

static void choose_codec(uint16_t cid) {
    // 1) AAC, if enabled, has not failed and phone offers it with suitable parameters.
    if (rcap.have_aac)
        log_line("MARK A2DP phone offers AAC: objects 0x%02X (0x40=MPEG-2 LC, 0x20=MPEG-4 LC), frequencies 0x%02lX (0x10=44100, 0x08=48000), channels 0x%02X, VBR %d, max. bitrate %lu",
                 rcap.aac_obj, (unsigned long)rcap.aac_freq, rcap.aac_ch, rcap.aac_vbr, (unsigned long)rcap.aac_bitrate);
    if (aac_ep && !force_sbc && rcap.have_aac) {
        avdtp_configuration_mpeg_aac_t cfg;
        memset(&cfg, 0, sizeof cfg);
        bool ok = true;
        if (aac_obj_override == 2 && (rcap.aac_obj & 0x20)) cfg.object_type = AVDTP_AAC_MPEG4_LC;   // experiment: force MPEG-4 AAC LC
        else if (aac_obj_override == 1 && (rcap.aac_obj & 0x40)) cfg.object_type = AVDTP_AAC_MPEG2_LC;
        else if (rcap.aac_obj & 0x40) cfg.object_type = AVDTP_AAC_MPEG2_LC;        // MPEG-2 AAC LC
        else if (rcap.aac_obj & 0x20) cfg.object_type = AVDTP_AAC_MPEG4_LC;   // MPEG-4 AAC LC
        else ok = false;
        if (rcap.aac_freq & (1u << 4)) cfg.sampling_frequency = 44100;
        else if (rcap.aac_freq & (1u << 3)) cfg.sampling_frequency = 48000;
        else ok = false;
        if (rcap.aac_ch & 0x04) cfg.channels = 2;
        else if (rcap.aac_ch & 0x08) cfg.channels = 1;
        else ok = false;
        cfg.vbr = rcap.aac_vbr ? 1 : 0;
        if (aac_vbr_override >= 0) cfg.vbr = aac_vbr_override;
        if (aac_fs_override == 48000 && (rcap.aac_freq & (1u << 3))) cfg.sampling_frequency = 48000;
        if (aac_fs_override == 44100 && (rcap.aac_freq & (1u << 4))) cfg.sampling_frequency = 44100;
        cfg.bit_rate = rcap.aac_bitrate ? (rcap.aac_bitrate < 320000 ? rcap.aac_bitrate : 320000) : 256000;
        if (aac_br_override != 0xFFFFFFFFu) cfg.bit_rate = aac_br_override;  // experiment: “aacbr” command
        cfg.drc = false;
        if (ok) {
            uint8_t st = a2dp_sink_set_config_mpeg_aac(cid, aac_seid, rcap.aac_seid, &cfg);
            log_line("MARK A2DP codec selection: AAC (phone endpoint %u, %lu Hz, %u ch., up to %lu bits per second), status 0x%02X (%s)", rcap.aac_seid,
                     (unsigned long)cfg.sampling_frequency, cfg.channels, (unsigned long)cfg.bit_rate, st, bt_status_name(st));
            if (st == ERROR_CODE_SUCCESS) {
                last_cfg_aac = true;
                return;
            }
        } else {
            log_line("MARK A2DP codec selection: AAC phone parameters are not suitable, use SBC");
        }
    }
    // 2) SBC — as BTstack itself would do.
    last_cfg_aac = false;
    avdtp_stream_endpoint_t *ep = avdtp_get_source_stream_endpoint_for_media_codec_and_type(AVDTP_CODEC_SBC, AVDTP_SINK);
    if (!rcap.have_sbc || !ep) {
        log_line("MARK A2DP codec selection: phone does not have a suitable endpoint");
        return;
    }
    avdtp_configuration_sbc_t cfg;
    cfg.sampling_frequency = avdtp_choose_sbc_sampling_frequency(ep, rcap.sbc_freq);
    cfg.channel_mode = avdtp_choose_sbc_channel_mode(ep, rcap.sbc_ch);
    cfg.block_length = avdtp_choose_sbc_block_length(ep, rcap.sbc_block);
    cfg.subbands = avdtp_choose_sbc_subbands(ep, rcap.sbc_sub);
    cfg.allocation_method = avdtp_choose_sbc_allocation_method(ep, rcap.sbc_alloc);
    cfg.max_bitpool_value = avdtp_choose_sbc_max_bitpool_value(ep, rcap.sbc_maxbp);
    cfg.min_bitpool_value = avdtp_choose_sbc_min_bitpool_value(ep, rcap.sbc_minbp);
    uint8_t st = a2dp_sink_set_config_sbc(cid, avdtp_stream_endpoint_seid(ep), rcap.sbc_seid, &cfg);
    log_line("MARK A2DP codec selection: SBC (phone %u endpoint), status 0x%02X (%s)", rcap.sbc_seid, st, bt_status_name(st));
}

static void a2dp_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != HCI_EVENT_A2DP_META) return;
    switch (hci_event_a2dp_meta_get_subevent_code(packet)) {
        case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_SBC_CONFIGURATION:
            rate_hz = a2dp_subevent_signaling_media_codec_sbc_configuration_get_sampling_frequency(packet);
            channels = a2dp_subevent_signaling_media_codec_sbc_configuration_get_num_channels(packet);
            active_codec = CODEC_SBC;
            log_line("MARK A2DP SBC: %lu Hz, channels %u, blocks %u, subbands %u, bitpool %u–%u",
                     (unsigned long)rate_hz, channels,
                     a2dp_subevent_signaling_media_codec_sbc_configuration_get_block_length(packet),
                     a2dp_subevent_signaling_media_codec_sbc_configuration_get_subbands(packet),
                     a2dp_subevent_signaling_media_codec_sbc_configuration_get_min_bitpool_value(packet),
                     a2dp_subevent_signaling_media_codec_sbc_configuration_get_max_bitpool_value(packet));
            break;
        case A2DP_SUBEVENT_SIGNALING_CONNECTION_ESTABLISHED: {
            memset(&rcap, 0, sizeof rcap);  // new setup session: phone endpoint capabilities are collected again
            if (a2dp_subevent_signaling_connection_established_get_status(packet) != ERROR_CODE_SUCCESS) break;
            sig_up = true;
            sig_con = a2dp_subevent_signaling_connection_established_get_con_handle(packet);
            a2dp_subevent_signaling_connection_established_get_bd_addr(packet, sig_addr);
            bd_addr_t phone;
            if (bt_phone_addr(phone) && memcmp(phone, sig_addr, sizeof(bd_addr_t)) != 0) {
                log_line("MARK A2DP connection from %s refused: not the phone found by AMS", bd_addr_to_str(sig_addr));
                gap_disconnect(sig_con);
            }
            break;
        }
        case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_MPEG_AAC_CAPABILITY:
            if (!rcap.have_aac) {
                rcap.have_aac = true;
                rcap.aac_seid = a2dp_subevent_signaling_media_codec_mpeg_aac_capability_get_remote_seid(packet);
                rcap.aac_obj = a2dp_subevent_signaling_media_codec_mpeg_aac_capability_get_object_type_bitmap(packet);
                rcap.aac_freq = a2dp_subevent_signaling_media_codec_mpeg_aac_capability_get_sampling_frequency_bitmap(packet);
                rcap.aac_ch = a2dp_subevent_signaling_media_codec_mpeg_aac_capability_get_channels_bitmap(packet);
                rcap.aac_vbr = a2dp_subevent_signaling_media_codec_mpeg_aac_capability_get_vbr(packet);
                rcap.aac_bitrate = a2dp_subevent_signaling_media_codec_mpeg_aac_capability_get_bit_rate(packet);
            }
            break;
        case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_SBC_CAPABILITY:
            if (!rcap.have_sbc) {
                rcap.have_sbc = true;
                rcap.sbc_seid = a2dp_subevent_signaling_media_codec_sbc_capability_get_remote_seid(packet);
                rcap.sbc_freq = a2dp_subevent_signaling_media_codec_sbc_capability_get_sampling_frequency_bitmap(packet);
                rcap.sbc_ch = a2dp_subevent_signaling_media_codec_sbc_capability_get_channel_mode_bitmap(packet);
                rcap.sbc_block = a2dp_subevent_signaling_media_codec_sbc_capability_get_block_length_bitmap(packet);
                rcap.sbc_sub = a2dp_subevent_signaling_media_codec_sbc_capability_get_subbands_bitmap(packet);
                rcap.sbc_alloc = a2dp_subevent_signaling_media_codec_sbc_capability_get_allocation_method_bitmap(packet);
                rcap.sbc_maxbp = a2dp_subevent_signaling_media_codec_sbc_capability_get_max_bitpool_value(packet);
                rcap.sbc_minbp = a2dp_subevent_signaling_media_codec_sbc_capability_get_min_bitpool_value(packet);
            }
            break;
        case A2DP_SUBEVENT_SIGNALING_CAPABILITIES_COMPLETE:
            choose_codec(a2dp_subevent_signaling_capabilities_complete_get_a2dp_cid(packet));
            break;
        case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_MPEG_AAC_CONFIGURATION:
            active_codec = CODEC_AAC;
            aac_rate = a2dp_subevent_signaling_media_codec_mpeg_aac_configuration_get_sampling_frequency(packet);
            aac_ch = a2dp_subevent_signaling_media_codec_mpeg_aac_configuration_get_num_channels(packet);
            rate_hz = aac_rate;
            channels = (uint8_t)aac_ch;
            log_line("MARK A2DP AAC: %lu Hz, channels %u, object type %u, VBR %u, max bitrate %lu bits per second", (unsigned long)aac_rate,
                     (unsigned)aac_ch, a2dp_subevent_signaling_media_codec_mpeg_aac_configuration_get_object_type(packet),
                     a2dp_subevent_signaling_media_codec_mpeg_aac_configuration_get_vbr(packet),
                     (unsigned long)a2dp_subevent_signaling_media_codec_mpeg_aac_configuration_get_bit_rate(packet));
            break;
        case A2DP_SUBEVENT_STREAM_ESTABLISHED: {
            uint8_t st = a2dp_subevent_stream_established_get_status(packet);  bool was_aac = last_cfg_aac; last_cfg_aac = false;  // a failure counts as an AAC refusal only in the session that chose AAC
            if (st != ERROR_CODE_SUCCESS) {
                log_line("MARK A2DP connection failed, status 0x%02X (%s)", st, bt_status_name(st));
                if (was_aac) {
                    if (aac_explicit) {
                        log_line("ERROR AAC: phone refused the specified parameters (status 0x%02X %s); SBC is not enabled: explicit AAC mode", st, bt_status_name(st));
                    } else {
                        force_sbc = true;  // phone refused AAC: only SBC from now on
                        log_line("MARK A2DP AAC rejected by phone: fallback to SBC");
                    }
                }
                break;
            }
            a2dp_cid = a2dp_subevent_stream_established_get_a2dp_cid(packet);
            stream_state = "open";
            log_line("MARK A2DP phone connection established (cid 0x%04X)", a2dp_cid);
            bt_vol_ramp_a2dp_up();
            break;
        }
        case A2DP_SUBEVENT_STREAM_STARTED:
            stream_state = "playing";
            if (active_codec == CODEC_AAC) {
                aac_active = aac_dec_init(aac_rate, (int)aac_ch);
                log_line(aac_active ? "MARK A2DP AAC: decoder started, memory %lu bytes" : "MARK A2DP AAC: decoder did not start (%lu)",
                         (unsigned long)aac_dec_heap_bytes());
                decoder_ready = false;
                if (!aac_active) {  // not enough memory or decoder error: disconnect
                    if (aac_explicit) {
                        log_line("ERROR AAC: decoder did not start, connection dropped; SBC is not enabled: explicit AAC mode");
                    } else {
                        force_sbc = true;
                        log_line("MARK A2DP AAC: decoder did not start, disconnecting; next is SBC");
                    }
                    a2dp_sink_disconnect(a2dp_cid);
                }
            } else {
                decoder_start();
            }
            aac_frames_ok = aac_frames_err = aac_wrap_err = aac_frames_zero = aac_dbg_n = 0;
            have_seq = false;
            memset(&tot, 0, sizeof(tot));
            tot.start_ms = to_ms_since_boot(get_absolute_time());
            rec_stream_start();
            log_line("MARK A2DP stream started");
            bt_note_stream_change();
            break;
        case A2DP_SUBEVENT_STREAM_SUSPENDED:
            stream_state = "pause";
            decoder_ready = false;
            aac_active = false;
            aac_dec_close();
            audio_out_stop();
            log_line("MARK A2DP pause");
            bt_note_stream_change();
            break;
        case A2DP_SUBEVENT_STREAM_RELEASED:
            stream_state = "closed";
            decoder_ready = false;
            aac_active = false;
            aac_dec_close();
            audio_out_stop();
            log_line("MARK A2DP stream closed");
            bt_note_stream_change();
            break;
        case A2DP_SUBEVENT_SIGNALING_CONNECTION_RELEASED:
            sig_up = false;
            stream_state = "no connection";
            a2dp_cid = 0;
            bt_vol_ramp_a2dp_down();
            decoder_ready = false;
            aac_active = false;
            aac_dec_close();
            active_codec = CODEC_NONE;
            if (aac_pending >= 0) {
                int want = aac_pending;
                aac_pending = -1;
                apply_aac(want != 0);
            }
            audio_out_stop();
            log_line("MARK A2DP connection with phone lost");
            break;
        default:
            break;
    }
}

// Classic pairing is not accepted (IPICO-203): the board is not visible, a PIN or a confirmation request is refused.
// The phone gets its Classic key from the LE pairing with the passkey (CTKD); a Classic key made without the passkey
// (an old pairing) is erased when it is used, and the link closes.
static void hci_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET) return;
    bd_addr_t addr;
    switch (hci_event_packet_get_type(packet)) {
        case BTSTACK_EVENT_STATE:
            if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING) {
                bt_working = true;
                next_try_ms = to_ms_since_boot(get_absolute_time()) + 3000;  // let the phone try to connect first
            }
            break;
        case HCI_EVENT_PIN_CODE_REQUEST:
            hci_event_pin_code_request_get_bd_addr(packet, addr);
            gap_pin_code_negative(addr);
            log_line("MARK A2DP PIN request from %s declined", bd_addr_to_str(addr));
            break;
        case HCI_EVENT_USER_CONFIRMATION_REQUEST:
            hci_event_user_confirmation_request_get_bd_addr(packet, addr);
            gap_ssp_confirmation_negative(addr);
            log_line("MARK A2DP Classic pairing declined (%s): pair over LE with the passkey", bd_addr_to_str(addr));
            break;
        case HCI_EVENT_ENCRYPTION_CHANGE:
        case HCI_EVENT_ENCRYPTION_CHANGE_V2: {
            hci_con_handle_t h = hci_event_encryption_change_get_connection_handle(packet);
            if (!hci_event_encryption_change_get_encryption_enabled(packet)) break;
            if (gap_get_connection_type(h) != GAP_CONNECTION_ACL || gap_authenticated(h)) break;
            hci_connection_t *c = hci_connection_for_handle(h);
            if (c) {
                gap_drop_link_key_for_bd_addr(c->address);
                log_line("MARK A2DP %s Classic key without the passkey: erased, link closed", bd_addr_to_str(c->address));
            }
            gap_disconnect(h);
            break;
        }
        case HCI_EVENT_AUTHENTICATION_COMPLETE_EVENT:
        {
            uint8_t as = hci_event_authentication_complete_get_status(packet);
            log_line("MARK A2DP authentication Classic: status 0x%02X (%s)", as, bt_status_name(as));
            break;
        }
        default:
            break;
    }
}

void a2dp_start(void) {
    hci_dump_init(&trace_impl);
    sdp_init();
    a2dp_sink_init();
    a2dp_sink_register_packet_handler(&a2dp_handler);
    a2dp_sink_register_media_handler(&media_handler);
    // AAC is registered before SBC: some sources take the first suitable endpoint from the list.
    if (aac_enabled) apply_aac(true);
    avdtp_stream_endpoint_t *ep = a2dp_sink_create_stream_endpoint(
        AVDTP_AUDIO, AVDTP_CODEC_SBC, sbc_capabilities, sizeof(sbc_capabilities), sbc_configuration,
        sizeof(sbc_configuration));
    if (!ep) log_line("MARK A2DP error: no SBC endpoint");
    ep_ready = true;

    memset(sdp_sink_record, 0, sizeof(sdp_sink_record));
    a2dp_sink_create_sdp_record(sdp_sink_record, sdp_create_service_record_handle(), AVDTP_SINK_FEATURE_MASK_HEADPHONE,
                                NULL, NULL);
    sdp_register_service(sdp_sink_record);
#if PROBE_AVRCP_ABSVOL
    avrcp_init();  // AVCTP service (PSM) for AVRCP
    avrcp_register_packet_handler(&avrcp_general_handler);
    avrcp_target_init();
    avrcp_target_register_packet_handler(&avrcp_target_handler);
    memset(sdp_avrcp_target_record, 0, sizeof(sdp_avrcp_target_record));
    avrcp_target_create_sdp_record(sdp_avrcp_target_record, sdp_create_service_record_handle(),
                                   1 << AVRCP_TARGET_SUPPORTED_FEATURE_CATEGORY_MONITOR_OR_AMPLIFIER, NULL, NULL);
    sdp_register_service(sdp_avrcp_target_record);
#endif

    gap_set_local_name(PROBE_BT_NAME);
    gap_set_class_of_device(COD_AUDIO_SPEAKER);
    gap_discoverable_control(0);  // IPICO-203: not visible; the phone finds the board over LE and pairs there
    gap_connectable_control(1);   // the paired phone still connects the sound itself
    gap_secure_connections_enable(true);  // needed for cross-transport keys (CTKD): one pairing gives both LE and Classic
    gap_ssp_set_io_capability(SSP_IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
    gap_ssp_set_auto_accept(0);  // confirmation requests come to hci_handler, which refuses them
    gap_set_default_link_policy_settings(LM_LINK_POLICY_ENABLE_ROLE_SWITCH | LM_LINK_POLICY_ENABLE_SNIFF_MODE);
    gap_set_allow_role_switch(true);

    hci_cb.callback = &hci_handler;
    hci_add_event_handler(&hci_cb);
    log_line("MARK A2DP sink is configured with the name \"%s\", class 0x%06X", PROBE_BT_NAME, COD_AUDIO_SPEAKER);
}

// The address to call: only the phone that bt/bt_ams.c identified by its AMS service (IPICO-203). The first key of the
// Classic key base was taken before: with the flags 0x02 (IPICO-202) CTKD also gives the Mac a Classic key, and the
// box called the Mac (status 0x06, PIN or Key Missing) instead of the iPhone. Mac keys stay, they are not called.
static bool bonded_phone(bd_addr_t out) {
    bd_addr_t a;
    if (!bt_phone_addr(a)) return false;  // the phone is not identified yet: nobody is called
    link_key_t key;
    link_key_type_t type;
    if (!gap_get_link_key_for_bd_addr(a, key, &type)) return false;  // no Classic key for it: nothing to call
    if (!gap_authenticated_for_link_key_type(type)) return false;   // a key made without the passkey is not used (IPICO-203)
    memcpy(out, a, sizeof(bd_addr_t));
    return true;
}

// On switch-on and then every 10 s, while there is no audio connection: open A2DP to the remembered phone ourselves
// (A2DP sink does not start the connection itself, and iPhone does not restore the connection itself after the Pico power is turned off)
void a2dp_task(void) {
    // a sound link from another device than the phone found by AMS closes once the phone is known (IPICO-203);
    // it was taken while the phone was still unknown (the single AVDTP place would be lost for the phone)
    bd_addr_t phone;
    if (sig_up && bt_phone_addr(phone) && memcmp(phone, sig_addr, sizeof(bd_addr_t)) != 0) {
        sig_up = false;
        log_line("MARK A2DP connection from %s closed: not the phone found by AMS", bd_addr_to_str(sig_addr));
        gap_disconnect(sig_con);
    }
    if (!bt_working || a2dp_cid != 0) return;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    if ((int32_t)(now - next_try_ms) < 0) return;
    next_try_ms = now + 10000;
    bd_addr_t addr;
    if (!bonded_phone(addr)) return;  // the phone is not identified or has no Classic key: we wait
    uint16_t cid = 0;
    uint8_t st = a2dp_sink_establish_stream(addr, &cid);
    tries++;
    log_line("MARK A2DP Autoconnection to %s: status 0x%02X (%s) (attempt %lu)", bd_addr_to_str(addr), st, bt_status_name(st), (unsigned long)tries);
}

// bt forget (IPICO-203): the sound link closes with the others
void a2dp_disconnect_all(void) {
    if (!sig_up) return;
    log_line("MARK A2DP connection with %s closed: bt forget", bd_addr_to_str(sig_addr));
    gap_disconnect(sig_con);
}

void a2dp_status(void) {
    log_line("A2DP stream=%s codec=%s AAC_ offered=%d cid=0x%04X %lu Hz channels=%u packets=%lu bytes=%lu pcm-blocks=%lu", stream_state,
             a2dp_codec_name(), aac_ep != NULL, a2dp_cid,
             (unsigned long)rate_hz, channels, (unsigned long)media_packets, (unsigned long)media_bytes,
             (unsigned long)pcm_blocks);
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
