// Codec choice: what the phone offers, AAC or SBC, and the AAC settings from the console.
#include "a2dp_internal.h"

#include <string.h>

#include "aac_dec.h"
#include "bt_codes.h"
#include "hardware/watchdog.h"
#include "log.h"
#include "pico/time.h"

a2dp_rcap_t rcap;
bool last_cfg_aac;  // the last stream setting was AAC (to fall back to SBC on failure)
bool aac_explicit;  // AAC requested by the console command (aac on, aacbr, aacvbr, aacfs): on refusal we do not fall back to SBC silently, but report an error.
bool force_sbc;     // after an AAC failure (phone refused, decoder did not start), until reboot or `aac on`, we take only SBC

static uint8_t aac_capabilities[6] = {0xC0, 0x01, 0x8C, 0x84, 0xE2, 0x00};
static uint8_t aac_configuration[6];
avdtp_stream_endpoint_t *aac_ep;
uint8_t aac_seid = 0xFF;
#ifndef PROBE_AAC_DEFAULT
#define PROBE_AAC_DEFAULT 1  // AAC is offered and selected when the phone supports it; if it fails, it falls back to SBC (see docs/aac.md)
#endif
bool aac_enabled = PROBE_AAC_DEFAULT;   // whether to offer AAC to the phone (aac on|off command; for comparison with SBC)
int aac_pending = -1;      // deferred switch (applied after the A2DP link is torn down)
static uint32_t aac_br_override = 0xFFFFFFFFu;  // 0xFFFFFFFF — take the value offered by the phone
static int aac_obj_override = 0;                 // 0 — as before (MPEG-2 LC, if offered), 1 — MPEG-2 LC, 2 — MPEG-4 LC (experiment: aacobj command)
static int aac_vbr_override = 0;                 // 0 — CBR (up to 320 kbit/s, measured 03.12.2026); -1 — as the phone proposes (VBR, ceiling ≈230); 1 — VBR forced
static uint32_t aac_fs_override = 0;             // 0 — auto (44100, otherwise 48000), otherwise forced
codec_t active_codec = CODEC_NONE;

void apply_aac(bool on) {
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

void choose_codec(uint16_t cid) {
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
