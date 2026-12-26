// Car order state machine (IPICO-191 / IPICO-192, round 3): pure, no hardware. Uses ams.h (ams_cmd_plan, ams_ignore_back_select).
// The board turns the radio's commands (PlayControl Previous/Next, select of an index) into AMS commands to the phone,
// one at a time, and sends `27 01` to the radio when the title of the requested track arrives.
// Owner's rule: the radio waits for the final ACK of every track command (0x29 03/04/08/09, 0x37). Every such command gets
// exactly one final ACK: at its arrival (ack_arrival) or when its order completes (settled, oldest first).
#ifndef CAR_ORDER_H
#define CAR_ORDER_H

#include <stdbool.h>
#include <stdint.h>

#define CO_QUEUE_MAX 4u
#define CO_TITLE_WAIT_MS 6000u  // after the last command of an order is acknowledged
#define CO_ATT_WAIT_MS 6000u    // a written command with no ATT response: a failure (from the write)
#define CO_T_WINDOW_MS 500u
#define CO_SWITCH_KEEP 4u  // phone-side switches remembered for T

typedef enum { CO_CMD_NONE = 0, CO_CMD_NEXT = 1, CO_CMD_PREV = 2 } co_cmd_t;
// START = PlayControl Previous 04/09 ('to the start of the track'); SELECT = 0x37 with index n; NEXT = PlayControl Next 03/08 (no number)
typedef enum { CO_RADIO_START = 0, CO_RADIO_SELECT = 1, CO_RADIO_NEXT = 2 } co_radio_kind_t;

typedef struct {
    co_cmd_t send;     // AMS command to write now (NONE = none)
    bool send_27_01;   // send `27 01` now
    uint32_t number;   // the number for it
    bool ignored;      // a 'back' select was ignored (the caller logs a line)
    bool dropped;      // the queue was full, the radio command is not executed
    uint8_t settled;   // final ACKs for completed earlier orders (oldest first)
    bool ack_arrival;  // the command that just arrived is answered now (ignored, dropped, no-op)
    uint32_t unsent_gen;  // generation of the command that timed out before its write (IPICO-197; 0 = none): bt/bt_order.c drops it
} co_out_t;

typedef struct {
    bool start;   // CO_RADIO_START (n unused) or a select of n
    uint32_t n;
    uint32_t t;   // T of a START, computed at its arrival
} co_queued_t;

typedef struct {
    uint32_t total;                   // size of the fake list
    uint32_t C;                       // number of the track on the phone (target of the last planned order)
    uint32_t C0;                      // C before the running order (a failure restores from it)
    uint32_t R;                       // number of our last 27 01
    uint32_t RN;                      // number the radio holds (its last non-ignored select; NEXT base)
    bool have27;                      // a 27 01 has been sent since the reset
    uint32_t last27_ms;               // when that 27 01 was sent (the 500 ms window of a back select)
    bool ignored;                     // a back select was ignored for this 27 01
    uint32_t sw_ms[CO_SWITCH_KEEP];   // times of the last phone-side switches (ring)
    uint8_t sw_n;
    uint8_t sw_next;
    bool active;                      // an order runs (commands or titles pending)
    bool in_flight;                   // a command waits for its ATT response
    bool in_written;                  // the command in flight was really written (co_written); false = not yet written
    uint32_t cmd_sent_ms;             // when that command was written
    uint8_t cmds_left;                // commands not yet sent
    co_cmd_t cmd;                     // direction of the order's commands
    uint8_t prefix;                   // Previous commands that only restart the track (pos >= 3500 ms): 1 or 0
    uint8_t confirmed;                // commands of the order acknowledged by the phone
    uint32_t titles;                  // titles still expected for the order
    uint32_t last_ack_ms;             // when the last command of the order was acknowledged
    uint32_t wseq;                    // counter of the AMS commands written by the module (generations)
    uint32_t in_gen;                  // generation of the command in flight
    uint32_t sw_in_order;             // phone-side switches during the running order (kept when it fails)
    uint8_t qn;                       // queued orders
    uint32_t tail;                    // target of the last queued order (valid while qn > 0)
    uint8_t qhead;
    co_queued_t q[CO_QUEUE_MAX];
} car_order_t;

// Rules (owner, 14.12.2026; IPICO-191 round 3):
// - C = number of the track on the phone; R = number of our last 27 01; RN = number the radio holds; T = phone-side switches
//   (a title with no command of ours) less than CO_T_WINDOW_MS ago (strict). A phone-side switch sends 27 01 at once with the
//   new C and sets R = C.
// - RN is the number the radio holds: every select sets RN = n (also a queued or a dropped one), NEXT sets RN = n with n = RN + 1
//   taken at ARRIVAL, so a second quick Next goes on from the first (the IPICO-190 repeated Next). A 27 01 sets RN = C.
//   START does not change RN.
// - SELECT n: diff = n - C (cyclic); a queued order is planned when it starts, with the C of the previous order's target.
//   At arrival the base is the target of the LAST queued order, or C when the queue is empty (the C the order will see).
// - A back select (diff < 0 against the base) within 500 ms after any real 27 01 (also one for a phone-side title), not yet ignored for
//   it: ignored at arrival and answered at once; 27 01 sent again with C (no new window). Checked also while busy or queued.
// - Select of a number outside the list (n >= total): ignored, answered at once, nothing changes.
// - Select of the base number while an order runs: no-op, answered at once, nothing queued.
// - Order complete (all commands acknowledged and no titles expected, or the 6 s title timeout) with the queue EMPTY and R != C:
//   one 27 01 with C; R == C: nothing. Queue NOT empty: no 27 01, the next order starts in the same call.
// - A written command with no ATT response within CO_ATT_WAIT_MS, or an ATT refusal, is a failure: the remaining commands are
//   not sent, no titles are expected, and C follows the CONFIRMED commands only (Previous: back by the confirmed ones beyond the
//   restart prefix; Next: forward by the confirmed ones). The order then completes as above.
// - An order command that times out BEFORE its write (co_written not called) is reported in co_out_t.unsent_gen, so bt/bt_order.c removes
//   it from its pending command (IPICO-197). A written command that times out is not reported (unsent_gen = 0).
// - Queue: one order running plus up to CO_QUEUE_MAX queued; a further radio command is dropped (ack_arrival).
void co_init(car_order_t *s, uint32_t total);                    // total = size of the fake list (tests use 10)
co_out_t co_reset(car_order_t *s, uint32_t current);             // phone disconnect: clears all; C = R = RN = current;
                                                                 // settled = the orders still owed a final ACK (running + queued)
co_out_t co_radio(car_order_t *s, co_radio_kind_t kind, uint32_t n, uint32_t pos_ms, uint32_t now_ms);
co_out_t co_att_ack(car_order_t *s, bool ok, uint32_t pos_ms, uint32_t now_ms);  // ATT response of the AMS command in flight
uint32_t co_inflight_gen(const car_order_t *s);  // generation of the command in flight (0 = none)
co_out_t co_att_ack_gen(car_order_t *s, bool ok, uint32_t gen, uint32_t pos_ms, uint32_t now_ms);  // answer of generation gen only
void co_written(car_order_t *s, uint32_t gen, uint32_t now_ms);  // the command of generation gen was really written now (6 s timer)
co_out_t co_title(car_order_t *s, uint32_t pos_ms, uint32_t now_ms);            // a new track title arrived from the phone
co_out_t co_tick(car_order_t *s, uint32_t pos_ms, uint32_t now_ms);             // called often; the 6 s waits
uint32_t co_current(const car_order_t *s);        // C: number of the track now on the phone (target of the last planned order)
uint32_t co_known_by_radio(const car_order_t *s); // R: number of our last `27 01`
uint32_t co_radio_number(const car_order_t *s);   // RN: number the radio holds (NEXT base)
uint8_t co_queue_len(const car_order_t *s);
uint8_t co_expected_titles(const car_order_t *s);
bool co_busy(const car_order_t *s);               // an order is running (commands or titles pending)

#endif
