// A2DP sink: sound from iPhone over Bluetooth Classic (SBC) → decoder → audio_out (I2S, Pico Audio Pack).
// Audio only: no HFP/HSP (calls stay on the phone), AVRCP is not enabled — names and buttons go over AMS (bt.c).
#ifndef A2DP_H
#define A2DP_H

#include <stdint.h>

void a2dp_start(void);   // configure A2DP and visibility; call from bt_init before Bluetooth power-on
void a2dp_task(void);    // in the main loop: automatic audio connection to the remembered phone
void a2dp_status(void);  // status line to the log
// Metrics per period (STAT lines in the log) and reset: radio, decoder, main loop. period_us is the length of the period.
void a2dp_stat_print(uint32_t period_us, uint32_t loop_n, uint32_t loop_avg_us, uint32_t loop_max_us, uint32_t loop_slow);

#endif
