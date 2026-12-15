// Bluetooth LE: Pico is an accessory "MINI iPod" for iPhone via Apple Media Service (AMS).
// LE only, without audio and hands-free. Titles and status from iPhone → ext_player; car buttons → iPhone.
#ifndef BT_H
#define BT_H

#include <stdbool.h>
#include <stdint.h>

bool bt_init(void);                               // start CYW43 + BTstack; false — error
void bt_task(void);                               // in the main loop
void bt_on_ctrl(const char *action, uint32_t arg);  // car button (from ext.c)
void bt_status(void);                             // status line to the log
int bt_phone_volume(void);                         // the phone's volume in permille (AMS Player Volume); -1 — not known
void bt_forget(void);                             // erase pairings
// Address of the phone identified by its AMS service, for A2DP (IPICO-203); false while there is none.
bool bt_phone_addr(uint8_t out[6]);
bool bt_send_command(uint8_t cmd);
// The phone's own A2DP stream changed (started, paused, closed): a radio Toggle right after it is dropped (IPICO-190).
void bt_note_stream_change(void);
void bt_vol_ramp_a2dp_up(void);    // A2DP established for this connection: may start the phone volume ramp (IPICO-130)
void bt_vol_ramp_a2dp_down(void);  // A2DP released: stops a running ramp
void bt_set_autoplay(bool on);  // Play when the head unit switched on iPod mode and the phone is connected
bool bt_get_autoplay(void);                // AMS Remote Command (0 play … 4 prev)

#endif
