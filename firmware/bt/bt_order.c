// Track order from the radio (IPICO-191): the order module and the waiting radio commands.
#include "bt_internal.h"

#include "ext.h"
#include "log.h"
#include "usbmode.h"

// Car order module (IPICO-191): the radio's commands become AMS commands one at a time; see car_order.h.
car_order_t order;
// Radio Toggle, Play and Pause that arrive while an order runs wait here, in arrival order (IPICO-191); the rules are in radio_wait.h.
radio_wait_t radio_wait;

// The generation of the order command written to the phone and not yet answered; the ATT answer must carry it (IPICO-191 review).
bool order_cmd_waiting;     // an order command waits in pending_cmd for its write
uint32_t order_cmd_gen;     // its generation
static int8_t order_cmd_code;      // its command (AMS_CMD_NEXT or AMS_CMD_PREV), to know it in pending_cmd (IPICO-197)

// Position of the phone now (for the order module): elapsed from its last PlaybackInfo plus the time since (IPICO-191).
uint32_t order_pos(uint32_t now) {
    return ams_est_position(pb_ms_last, pb_time_last, now, pb_playing);
}

// Applies one result of the order module: 27 01, the radio's final ACKs, the AMS writes, and the log lines (IPICO-191).
void order_apply(const co_out_t *o) {
    iap_ctx_t *ctx = usbmode_iap();
    if (o->ignored) log_line("MARK EXT back select ignored: 27 01 with number %lu again", (unsigned long)o->number);
    if (o->dropped) log_line("MARK EXT radio order dropped: the queue of %u is full", (unsigned)CO_QUEUE_MAX);
    if (o->send_27_01) ext_set_track(ctx, o->number, 0);
    if (o->ack_arrival) ext_track_settled_last(ctx);  // the command that just arrived (ignored, dropped, no-op)
    for (uint8_t i = 0; i < o->settled; i++) ext_track_settled(ctx);  // completed earlier orders, oldest first
    ext_player.index = co_current(&order);  // the radio's index queries see the target of the order
    if (o->unsent_gen != 0 && order_cmd_waiting && order_cmd_gen == o->unsent_gen) {
        // the order's command timed out before its write: it must not be written later (IPICO-197).
        // Another command may have taken the pending slot since (bt_send_command overwrites it): that one stays.
        if (pending_cmd == order_cmd_code) pending_cmd = -1;
        order_cmd_waiting = false;
    }
    if (o->send != CO_CMD_NONE) {
        const uint8_t cmd = o->send == CO_CMD_NEXT ? AMS_CMD_NEXT : AMS_CMD_PREV;
        if (!bt_send_command(cmd)) {  // the phone is not ready: the command fails at once (confirmed 0)
            const uint32_t now = to_ms_since_boot(get_absolute_time());
            co_out_t f = co_att_ack(&order, false, order_pos(now), now);
            order_apply(&f);
        } else {
            order_cmd_waiting = true;
            order_cmd_code = (int8_t)cmd;
            order_cmd_gen = co_inflight_gen(&order);
        }
    }
}

// Phone disconnect: the order module is cleared; every order still owed its final ACK is answered (IPICO-191).
void order_apply_reset(void) {
    co_out_t o = co_reset(&order, co_current(&order));
    order_apply(&o);
}

// Radio Toggle, Play and Pause: sent now when no order runs and nothing waits, otherwise kept in arrival order (IPICO-191).
void radio_media_cmd(uint8_t cmd) {
    switch (rw_add(&radio_wait, cmd, co_busy(&order), co_queue_len(&order))) {
    case RW_SEND_NOW:
        bt_send_command(cmd);
        break;
    case RW_DROPPED:
        log_line("MARK EXT radio command dropped: the wait of %u is full", (unsigned)RADIO_WAIT_MAX);
        break;
    default:  // RW_WAITING
        break;
    }
}

// Sends the next waiting radio command when the order module is idle and the link has no command pending.
static void radio_wait_flush(void) {
    if (!rw_can_flush(&radio_wait, co_busy(&order), co_queue_len(&order), pending_cmd >= 0 || cmd_in_flight >= 0)) return;
    bt_send_command(rw_pop(&radio_wait));
}

// Called from bt_task: the order's 6 s title wait and the waiting radio commands (IPICO-191).
void order_tick(void) {
    const uint32_t now = to_ms_since_boot(get_absolute_time());
    co_out_t o = co_tick(&order, order_pos(now), now);
    order_apply(&o);
    radio_wait_flush();
}
