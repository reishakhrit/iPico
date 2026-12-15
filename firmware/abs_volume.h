// AVRCP absolute volume: the level the box asks the phone to use (IPICO-130, build 0.9 test).
// Pure arithmetic, no hardware: checked on the host by tests.
#ifndef ABS_VOLUME_H
#define ABS_VOLUME_H

#include <stdint.h>

// Target level in percent of the phone's volume range, set once after the phone connects over AVRCP.
#define ABS_VOLUME_TARGET_PERCENT 80

// AVRCP absolute volume (0..127) for a percent value; values above 100 are clamped; rounded to nearest.
uint8_t abs_volume_from_percent(uint32_t percent);

#endif
