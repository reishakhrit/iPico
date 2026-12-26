// A2DP sink: sound from iPhone over Bluetooth Classic (SBC) → decoder → audio_out (I2S, Pico Audio Pack).
// Audio only: no HFP/HSP (calls stay on the phone), AVRCP is not enabled — names and buttons go over AMS (bt/bt_ams.c).
#ifndef A2DP_H
#define A2DP_H

#include <stdbool.h>
#include <stdint.h>

void a2dp_start(void);   // configure A2DP and visibility; call from bt_init before Bluetooth power-on
void a2dp_task(void);    // in the main loop: automatic audio connection to the remembered phone
void a2dp_set_aac_bitrate(uint32_t bps);  // experiment: bitrate in SetConfiguration (0xFFFFFFFF — as the phone offers); reconnects the sound
void a2dp_set_aac_obj(int v);              // experiment: AAC object type (0 auto, 1 MPEG-2 LC, 2 MPEG-4 LC); reconnects the sound
void a2dp_set_aac_vbr(int v);              // experiment: VBR flag in SetConfiguration (-1 auto); reconnects the sound
void a2dp_set_aac_fs(uint32_t hz);         // experiment: AAC frequency (0 auto); reconnects the sound
void a2dp_note_watchdog(uint32_t mark);    // report the watchdog reset mark: after a failure in AAC — only SBC
void a2dp_set_aac(bool on);          // whether to offer AAC to the phone (besides SBC); applies to a new connection
const char *a2dp_codec_name(void);   // codec of the current stream: SBC, AAC or “none”
void a2dp_set_trace(bool on);        // whether to print AVDTP signaling (codec selection diagnostics)
void a2dp_aac_selftest(void);        // diagnostics: run the AAC decoder on the bench and measure time, stack, memory
void a2dp_disconnect_all(void);  // close the sound link (bt forget, IPICO-203)
void a2dp_status(void);  // status line to the log
// Metrics per period (STAT lines in the log) and reset: radio, decoder, main loop. period_us is the length of the period.
void a2dp_stat_print(uint32_t period_us, uint32_t loop_n, uint32_t loop_avg_us, uint32_t loop_max_us, uint32_t loop_slow);

#endif
