#include "a2dp_internal.h"

#include <string.h>

#include "aac_dec.h"
#include "audio_out.h"
#include "bt.h"
#include "bt_codes.h"
#include "log.h"
#include "pico/time.h"
#include "rec.h"

#ifndef PROBE_BT_NAME
#define PROBE_BT_NAME "MINI iPod"
#endif

// Device class: Audio + Rendering services, main class Audio/Video, subclass Loudspeaker.
// There is no telephony in the class (see the project memory bt-no-handsfree).
#define COD_AUDIO_SPEAKER 0x240414

static uint8_t sdp_sink_record[150];
#if PROBE_AVRCP_ABSVOL
static uint8_t sdp_avrcp_target_record[150];
#endif
bool ep_ready;  // A2DP launched (a2dp_start executed)
// accepts any SBC parameters (frequencies, channel modes, blocks, subbands), bitpool 2–53
static uint8_t sbc_capabilities[] = {0xFF, 0xFF, 2, 53};
static uint8_t sbc_configuration[4];
static btstack_packet_callback_registration_t hci_cb;

uint16_t a2dp_cid;
static uint32_t rate_hz;
static uint8_t channels;
static const char *stream_state = "no connection";
static bool bt_working;        // Bluetooth launched (HCI_STATE_WORKING)
// The device of the A2DP signaling link (IPICO-203): only the phone found by AMS may keep it, incoming links included.
static bool sig_up;
static hci_con_handle_t sig_con;
static bd_addr_t sig_addr;
static uint32_t next_try_ms;   // Next time to try connecting to the phone on our own
static uint32_t tries;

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
