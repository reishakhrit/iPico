// Radio wait of Toggle, Play and Pause (IPICO-191 / IPICO-38): pure, see radio_wait.h. No log, no hardware.
#include "radio_wait.h"

rw_result_t rw_add(radio_wait_t *w, uint8_t cmd, bool order_busy, uint8_t order_queue_len) {
    if (!order_busy && order_queue_len == 0 && w->n == 0) return RW_SEND_NOW;
    if (w->n >= RADIO_WAIT_MAX) return RW_DROPPED;
    w->cmd[w->n++] = cmd;
    return RW_WAITING;
}

bool rw_can_flush(const radio_wait_t *w, bool order_busy, uint8_t order_queue_len, bool link_cmd_pending) {
    return w->n > 0 && !order_busy && order_queue_len == 0 && !link_cmd_pending;
}

uint8_t rw_pop(radio_wait_t *w) {
    const uint8_t cmd = w->cmd[0];
    for (uint8_t i = 1; i < w->n; i++) w->cmd[i - 1] = w->cmd[i];
    w->n--;
    return cmd;
}

void rw_clear(radio_wait_t *w) {
    w->n = 0;
}
