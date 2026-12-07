// Sound output on the Pimoroni Pico Audio Pack board: PIO I2S + DMA over the ring (audio_ring.h).
// Pins: DATA GP9, BCK GP10, LRCK GP11. GP22 (board MUTE) is not touched by default — as in the Pimoroni demo;
// The `amp` console command lets you control it manually.
#ifndef AUDIO_OUT_H
#define AUDIO_OUT_H

// Makeup gain (vol auto on|off) is a build switch, off in build 0.9: the box sets the phone volume instead (IPICO-130).
#ifndef PROBE_MAKEUP_GAIN
#define PROBE_MAKEUP_GAIN 0
#endif

#include <stdbool.h>
#include <stdint.h>

bool audio_out_init(void);  // PIO + DMA started, silence is output
void audio_out_task(void);  // in the main loop: track the DMA position (more often than every 45 ms)

// PCM frames from decoder A2DP (channels 1 or 2, alternating L,R), the frequency of the stream.
void audio_out_push(const int16_t *pcm, uint32_t frames, int channels, uint32_t rate_hz);
void audio_out_stop(void);  // flow stopped (pause, break)

void audio_out_set_volume(uint32_t percent);  // 0..100
uint32_t audio_out_get_volume(void);
#if PROBE_MAKEUP_GAIN
void audio_out_set_makeup(bool on);            // makeup gain for a quiet phone (console: vol auto on|off), default off
bool audio_out_get_makeup(void);
#endif
void audio_out_set_phone_volume(int permille); // the phone's volume (AMS) in permille, -1 — not known
void audio_out_adj_freeze(bool on, int ppm);  // frequency adjustment freeze (ADJ-0): on — constant correction ppm (0 — none), off — normal
void audio_out_tone(uint32_t hz);  // test sine directly into I2S (0 — off); the A2DP stream is ignored at that time
void audio_out_amp(int mode);  // 0 — GP22 low, 1 — high, -1 — release (input without pull-up)
void audio_out_pattern(bool on, uint32_t word);  // diagnostics: the ring buffer is filled with a constant word, ring logic disabled
void audio_out_probe22(void);  // diagnostics: reads GP22 without a pull-up, with a pull-up and a pull-down (is the board connected, where it pulls MUTE)
void audio_out_scan(void);     // board seating diagnostics: reading free GPIO pins with pull-ups and pull-downs
void audio_out_pins(void);     // diagnostics: output pin functions, whether DATA/BCK/LRCK switch, state of the PIO state machine and DMA
void audio_out_stat_print(void);  // ring metrics for the period (STAT line) and reset
void audio_out_status(void);   // status line to the log
void audio_out_fault_counts(uint32_t *underruns, uint32_t *overruns, uint32_t *lost_frames);  // for the 60 s summary

#endif
