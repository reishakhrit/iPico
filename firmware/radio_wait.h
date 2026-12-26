// Radio Toggle, Play and Pause that wait for the car order module (IPICO-191 / IPICO-38): pure, no hardware, no BTstack.
// bt/bt_order.c keeps the commands in a radio_wait_t and does the sending and the log lines; this module decides what happens.
// Rule: a radio command is sent now only when no order runs, no command waits in the order module and nothing waits here.
// Otherwise it waits here in arrival order; when the wait is full (RADIO_WAIT_MAX) the new command is dropped.
// A waiting command is sent (flushed) when the order module is idle and the link has no command pending.
#ifndef RADIO_WAIT_H
#define RADIO_WAIT_H

#include <stdbool.h>
#include <stdint.h>

#define RADIO_WAIT_MAX 4u

typedef struct {
    uint8_t cmd[RADIO_WAIT_MAX];  // waiting AMS commands, oldest first
    uint8_t n;                    // how many wait
} radio_wait_t;

typedef enum {
    RW_SEND_NOW = 0,  // the caller sends the command now (nothing is stored)
    RW_WAITING,       // the command is stored at the end of the wait
    RW_DROPPED        // the wait is full: the command is not executed (the caller logs it)
} rw_result_t;

// A radio command arrives. order_busy = co_busy(order); order_queue_len = co_queue_len(order).
rw_result_t rw_add(radio_wait_t *w, uint8_t cmd, bool order_busy, uint8_t order_queue_len);

// The oldest waiting command may be sent now: the order module is idle and the link has no command pending.
// link_cmd_pending = a command waits in pending_cmd or is in flight (cmd_in_flight).
bool rw_can_flush(const radio_wait_t *w, bool order_busy, uint8_t order_queue_len, bool link_cmd_pending);

// Removes the oldest waiting command and returns it. Call only when rw_can_flush() is true.
uint8_t rw_pop(radio_wait_t *w);

// Empties the wait (phone disconnect).
void rw_clear(radio_wait_t *w);

#endif
