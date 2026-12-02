#include "a2dp.h"

#include <string.h>

#include "audio_out.h"
#include "btstack.h"
#include "log.h"
#include "pico/time.h"

#ifndef PROBE_BT_NAME
#define PROBE_BT_NAME "MINI iPod"
#endif

// Device class: Audio + Rendering services, main class Audio/Video, subclass Loudspeaker.
// There is no telephony in the class (see the project memory bt-no-handsfree).
#define COD_AUDIO_SPEAKER 0x240414

static uint8_t sdp_sink_record[150];
// accepts any SBC parameters (frequencies, channel modes, blocks, subbands), bitpool 2–53
static uint8_t sbc_capabilities[] = {0xFF, 0xFF, 2, 53};
static uint8_t sbc_configuration[4];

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

// Media packet: 12 bytes RTP + 1 byte SBC header + SBC frames
static void media_handler(uint8_t seid, uint8_t *packet, uint16_t size) {
    (void)seid;
    if (!decoder_ready || size <= 13) return;
    media_packets++;
    media_bytes += size;
    uint32_t t0 = time_us_32();
    // radio metrics: RTP number (bytes 2–3), interval between packets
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
    st.frames += packet[12] & 0x0F;
    decoder->decode_signed_16(&decoder_ctx, 0, packet + 13, (uint16_t)(size - 13));
    uint32_t dt = time_us_32() - t0;
    st.dec_sum_us += dt;
    st.dec_n++;
    if (dt > st.dec_max_us) st.dec_max_us = dt;
}

static void a2dp_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void)channel;
    (void)size;
    if (packet_type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != HCI_EVENT_A2DP_META) return;
    switch (hci_event_a2dp_meta_get_subevent_code(packet)) {
        case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_SBC_CONFIGURATION:
            rate_hz = a2dp_subevent_signaling_media_codec_sbc_configuration_get_sampling_frequency(packet);
            channels = a2dp_subevent_signaling_media_codec_sbc_configuration_get_num_channels(packet);
            log_line("MARK A2DP SBC: %lu Hz, channels %u, blocks %u, subbands %u, bitpool %u–%u",
                     (unsigned long)rate_hz, channels,
                     a2dp_subevent_signaling_media_codec_sbc_configuration_get_block_length(packet),
                     a2dp_subevent_signaling_media_codec_sbc_configuration_get_subbands(packet),
                     a2dp_subevent_signaling_media_codec_sbc_configuration_get_min_bitpool_value(packet),
                     a2dp_subevent_signaling_media_codec_sbc_configuration_get_max_bitpool_value(packet));
            break;
        case A2DP_SUBEVENT_STREAM_ESTABLISHED: {
            uint8_t st = a2dp_subevent_stream_established_get_status(packet);
            if (st != ERROR_CODE_SUCCESS) {
                log_line("MARK A2DP connection failed, status 0x%02X", st);
                break;
            }
            a2dp_cid = a2dp_subevent_stream_established_get_a2dp_cid(packet);
            stream_state = "open";
            log_line("MARK A2DP phone connection established (cid 0x%04X)", a2dp_cid);
            break;
        }
        case A2DP_SUBEVENT_STREAM_STARTED:
            stream_state = "playing";
            decoder_start();
            have_seq = false;
            memset(&tot, 0, sizeof(tot));
            tot.start_ms = to_ms_since_boot(get_absolute_time());
            log_line("MARK A2DP stream started");
            break;
        case A2DP_SUBEVENT_STREAM_SUSPENDED:
            stream_state = "pause";
            decoder_ready = false;
            audio_out_stop();
            log_line("MARK A2DP pause");
            break;
        case A2DP_SUBEVENT_STREAM_RELEASED:
            stream_state = "closed";
            decoder_ready = false;
            audio_out_stop();
            log_line("MARK A2DP stream closed");
            break;
        case A2DP_SUBEVENT_SIGNALING_CONNECTION_RELEASED:
            stream_state = "no connection";
            a2dp_cid = 0;
            decoder_ready = false;
            audio_out_stop();
            log_line("MARK A2DP connection with phone lost");
            break;
        default:
            break;
    }
}

// Classic pairing: no input or output (Just Works); we accept confirmations ourselves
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
            gap_pin_code_response(addr, "0000");
            log_line("MARK A2DP PIN request from %s", bd_addr_to_str(addr));
            break;
        case HCI_EVENT_USER_CONFIRMATION_REQUEST:
            hci_event_user_confirmation_request_get_bd_addr(packet, addr);
            gap_ssp_confirmation_response(addr);
            log_line("MARK A2DP Classic pairing confirmed (%s)", bd_addr_to_str(addr));
            break;
        case HCI_EVENT_AUTHENTICATION_COMPLETE_EVENT:
            log_line("MARK A2DP authentication Classic: status 0x%02X",
                     hci_event_authentication_complete_get_status(packet));
            break;
        default:
            break;
    }
}

void a2dp_start(void) {
    sdp_init();
    a2dp_sink_init();
    a2dp_sink_register_packet_handler(&a2dp_handler);
    a2dp_sink_register_media_handler(&media_handler);
    avdtp_stream_endpoint_t *ep = a2dp_sink_create_stream_endpoint(
        AVDTP_AUDIO, AVDTP_CODEC_SBC, sbc_capabilities, sizeof(sbc_capabilities), sbc_configuration,
        sizeof(sbc_configuration));
    if (!ep) log_line("MARK A2DP error: no SBC endpoint");

    memset(sdp_sink_record, 0, sizeof(sdp_sink_record));
    a2dp_sink_create_sdp_record(sdp_sink_record, sdp_create_service_record_handle(), AVDTP_SINK_FEATURE_MASK_HEADPHONE,
                                NULL, NULL);
    sdp_register_service(sdp_sink_record);

    gap_set_local_name(PROBE_BT_NAME);
    gap_set_class_of_device(COD_AUDIO_SPEAKER);
    gap_discoverable_control(1);
    gap_connectable_control(1);
    gap_secure_connections_enable(true);  // needed for cross-transport keys (CTKD): one pairing gives both LE and Classic
    gap_ssp_set_io_capability(SSP_IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
    gap_ssp_set_auto_accept(1);
    gap_set_default_link_policy_settings(LM_LINK_POLICY_ENABLE_ROLE_SWITCH | LM_LINK_POLICY_ENABLE_SNIFF_MODE);
    gap_set_allow_role_switch(true);

    hci_cb.callback = &hci_handler;
    hci_add_event_handler(&hci_cb);
    log_line("MARK A2DP sink is configured with the name \"%s\", class 0x%06X", PROBE_BT_NAME, COD_AUDIO_SPEAKER);
}

// The address of the remembered phone is taken from the Classic key base (first found)
static bool bonded_phone(bd_addr_t out) {
    btstack_link_key_iterator_t it;
    if (!gap_link_key_iterator_init(&it)) return false;
    bd_addr_t a;
    link_key_t key;
    link_key_type_t type;
    bool found = false;
    if (gap_link_key_iterator_get_next(&it, a, key, &type)) {
        memcpy(out, a, sizeof(bd_addr_t));
        found = true;
    }
    gap_link_key_iterator_done(&it);
    return found;
}

// On switch-on and then every 10 s, while there is no audio connection: open A2DP to the remembered phone ourselves
// (A2DP sink does not start the connection itself, and iPhone does not restore the connection itself after the Pico power is turned off)
void a2dp_task(void) {
    if (!bt_working || a2dp_cid != 0) return;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    if ((int32_t)(now - next_try_ms) < 0) return;
    next_try_ms = now + 10000;
    bd_addr_t addr;
    if (!bonded_phone(addr)) return;  // There are no paired phones — we wait for the first pairing
    uint16_t cid = 0;
    uint8_t st = a2dp_sink_establish_stream(addr, &cid);
    tries++;
    log_line("MARK A2DP Autoconnection to %s: status 0x%02X (attempt %lu)", bd_addr_to_str(addr), st, (unsigned long)tries);
}

void a2dp_status(void) {
    log_line("A2DP stream=%s cid=0x%04X %lu Hz channels=%u packets=%lu bytes=%lu pcm-blocks=%lu", stream_state, a2dp_cid,
             (unsigned long)rate_hz, channels, (unsigned long)media_packets, (unsigned long)media_bytes,
             (unsigned long)pcm_blocks);
}

void a2dp_stat_print(uint32_t period_us, uint32_t loop_n, uint32_t loop_avg_us, uint32_t loop_max_us, uint32_t loop_slow) {
    if (st.pkts == 0 && loop_n == 0) return;
    uint32_t per = period_us ? period_us : 1;
    uint32_t dec_avg = st.dec_n ? (uint32_t)(st.dec_sum_us / st.dec_n) : 0;
    uint32_t int_avg = st.int_n ? (uint32_t)(st.int_sum_us / st.int_n) : 0;
    log_line("STAT radio: packets=%lu (%.1f/s) lost=%lu interval-us avg=%lu max=%lu pauses>50 ms=%lu SBC/ frames per packet=%.1f bytes per s=%lu",
             (unsigned long)st.pkts, st.pkts * 1e6 / per, (unsigned long)st.lost, (unsigned long)int_avg,
             (unsigned long)st.int_max_us, (unsigned long)st.slow50, st.pkts ? (double)st.frames / st.pkts : 0.0,
             (unsigned long)((uint64_t)st.bytes * 1000000u / per));
    log_line("STAT total since stream start (%lu s): packets=%lu lost=%lu (%.3f%%) pauses>50 ms=%lu longest-pause=%lu ms",
             (unsigned long)((to_ms_since_boot(get_absolute_time()) - tot.start_ms) / 1000u), (unsigned long)tot.pkts,
             (unsigned long)tot.lost, tot.pkts + tot.lost ? tot.lost * 100.0 / (tot.pkts + tot.lost) : 0.0,
             (unsigned long)tot.slow50, (unsigned long)(tot.max_gap_us / 1000u));
    log_line("STAT decoder: per-packet-us avg=%lu max=%lu load=%.1f%% bad-frames=%d zeros=%d good=%d",
             (unsigned long)dec_avg, (unsigned long)st.dec_max_us, st.dec_sum_us * 100.0 / per, decoder_ctx.bad_frames_nr,
             decoder_ctx.zero_frames_nr, decoder_ctx.good_frames_nr);
    log_line("STAT loop: passes=%lu avg-us=%lu max-us=%lu pauses>20 ms=%lu", (unsigned long)loop_n,
             (unsigned long)loop_avg_us, (unsigned long)loop_max_us, (unsigned long)loop_slow);
    memset(&st, 0, sizeof(st));
}
