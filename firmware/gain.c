#include "gain.h"

uint32_t makeup_gain_q8(int phone_permille, uint32_t ref_permille) {
    if (phone_permille < 0 || (uint32_t)phone_permille >= ref_permille) return GAIN_UNITY;
    if (phone_permille == 0) return GAIN_MAX_Q8;
    uint32_t m = ref_permille * GAIN_UNITY / (uint32_t)phone_permille;  // ref / phone, in Q8
    return m > GAIN_MAX_Q8 ? GAIN_MAX_Q8 : m;
}

uint32_t combine_gain_q8(uint32_t user_q8, uint32_t makeup_q8) {
    uint32_t g = user_q8 * makeup_q8 / GAIN_UNITY;  // Q8 * Q8 / 256 = Q8
    return g > GAIN_MAX_Q8 ? GAIN_MAX_Q8 : g;
}
