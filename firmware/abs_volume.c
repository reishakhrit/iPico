#include "abs_volume.h"

uint8_t abs_volume_from_percent(uint32_t percent) {
    if (percent > 100) percent = 100;
    return (uint8_t)((percent * 127u + 50u) / 100u);  // 80 -> 101.6 -> 102
}
