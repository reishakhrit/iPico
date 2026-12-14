// Car order state machine (IPICO-191 / IPICO-192): pure, no hardware. Uses ams.h (ams_cmd_plan, ams_ignore_back_select).
// The board turns the radio's commands (PlayControl Previous/Next, select of an index) into AMS commands to the phone,
// one at a time, and sends `27 01` to the radio when the title of the requested track arrives.
#ifndef CAR_ORDER_H
#define CAR_ORDER_H

#include <stdbool.h>
#include <stdint.h>

#define CO_QUEUE_MAX 4u
#define CO_TITLE_WAIT_MS 6000u  // after the last command of an order is acknowledged
#define CO_T_WINDOW_MS 500u

typedef enum { CO_CMD_NONE = 0, CO_CMD_NEXT = 1, CO_CMD_PREV = 2 } co_cmd_t;
// START = PlayControl Previous 04/09 ('to the start of the track'); SELECT = 0x37 with index n; NEXT = PlayControl Next 03/08 (no number)
typedef enum { CO_RADIO_START = 0, CO_RADIO_SELECT = 1, CO_RADIO_NEXT = 2 } co_radio_kind_t;

typedef struct {
    co_cmd_t send;     // AMS command to write now (NONE = none)
    bool send_27_01;   // send `27 01` now
    uint32_t number;   // the number for it
    bool ignored;      // a 'back' select was ignored (the caller logs a line)
    bool dropped;      // the queue was full, the radio command is not executed
    bool ack_arrival;  // the command that JUST arrived must be answered now (ignored, dropped, no-op at arrival): the caller
                       // answers it with its own final ACK, not with the oldest owed one (IPICO-191 round 3)
    uint8_t settled;   // how many EARLIER radio commands (completed orders, oldest first, FIFO) may get their final ACK now
} co_out_t;

#define CO_SWITCH_KEEP 4  // phone-side switches remembered for T

typedef struct {
    bool start;   // CO_RADIO_START (n unused) or a select of n
    uint32_t n;
} co_queued_t;

typedef struct {
    uint32_t total;                   // size of the fake list
    uint32_t C;                       // number of the track on the phone (target of the last planned order)
    uint32_t R;                       // number of our last 27 01
    bool have27;                      // a 27 01 has been sent since the reset
    uint32_t last27_ms;               // when that 27 01 was sent (the 500 ms window of a back select)
    bool ignored;                     // a back select was ignored for this 27 01
    uint32_t sw_ms[CO_SWITCH_KEEP];   // times of the last phone-side switches (ring)
    uint8_t sw_n;
    uint8_t sw_next;
    bool active;                      // an order runs (commands or titles pending)
    bool in_flight;                   // a command waits for its ATT response
    uint8_t cmds_left;                // commands not yet sent
    co_cmd_t cmd;                     // direction of the order's commands
    uint32_t titles;                  // titles still expected for the order
    uint32_t last_ack_ms;             // when the last command of the order was acknowledged
    uint8_t qn;                       // queued orders
    uint8_t qhead;
    co_queued_t q[CO_QUEUE_MAX];
} car_order_t;

// Rules (owner, 14.12.2026; IPICO-191 / IPICO-192):
// - C = number of the track on the phone; R = number of our last 27 01; T = phone-side switches (a title with no command of ours)
//   less than CO_T_WINDOW_MS ago (strict). A phone-side switch sends 27 01 at once with the new C and sets R = C.
// - Radio number (co_radio_number): the number the radio holds. It is set to n by every non-ignored SELECT, to the sent
//   number by every 27 01 (also the resend of an ignore), and is unchanged by START. After co_reset it is current.
// - NEXT (PlayControl Next): n = radio number + 1, taken at ARRIVAL and kept in the queue.
// - START: T (phone-side switches within CO_T_WINDOW_MS before the ARRIVAL) is stored with the queue entry and used
//   when the order starts; it is not recomputed at start.
// - SELECT n: diff = n - C (cyclic); a queued order is planned when it starts, with the C of the previous order's target.
// - Arrival answers (ack_arrival, nothing queued, nothing sent): a no-op against C (SELECT of C, including while an order
//   runs: C is the target of the running order); an ignored 'back' select; a dropped command. The ignore check runs at
//   arrival ALWAYS (also while an order runs or the queue is not empty): a 'back' select (diff < 0 against C) within
//   500 ms (inclusive, the ignore window) after any real 27 01, once per 27 01.
// - Order complete (all commands acknowledged and no titles expected, or the 6 s title timeout, or a failure) with the queue
//   EMPTY and R != C: one 27 01 with number C (R = C, the window starts); R == C: nothing. Queue NOT empty: no 27 01, the
//   next order starts in the same call. A no-op order (START with T == 0 and pos < 3500) completes at once.
// - Failure: an ATT failure (co_att_ack ok=false) or an in-flight timeout (>= 6000 ms from the write of a command, checked in
//   co_tick) cancels the rest of the order; C follows the CONFIRMED commands only:
//   Previous plan: C = C_start - max(0, confirmed - restart), restart = 1 when pos >= 3500 at planning, else 0;
//   Next plan: C = C_start + confirmed; START plan: the same as Previous (the restart is the first Previous).
// - Queue: one order running plus up to CO_QUEUE_MAX queued; a further radio command is dropped (ack_arrival, settled 0).
// - co_reset (phone disconnect) returns settled = 1 (if an order runs) + the queue length: every radio command still waiting
//   gets its final ACK now.
void co_init(car_order_t *s, uint32_t total);                    // total = size of the fake list (tests use 10)
co_out_t co_reset(car_order_t *s, uint32_t current);             // phone connect/disconnect: clears orders, queue, windows; C = R = current; no 27 01 known
co_out_t co_radio(car_order_t *s, co_radio_kind_t kind, uint32_t n, uint32_t pos_ms, uint32_t now_ms);
co_out_t co_att_ack(car_order_t *s, bool ok, uint32_t pos_ms, uint32_t now_ms);  // ATT response of the AMS command in flight
co_out_t co_title(car_order_t *s, uint32_t pos_ms, uint32_t now_ms);            // a new track title arrived from the phone
co_out_t co_tick(car_order_t *s, uint32_t pos_ms, uint32_t now_ms);             // called often; handles the 6 s wait
uint32_t co_current(const car_order_t *s);        // C: number of the track now on the phone (target of the last planned order)
uint32_t co_known_by_radio(const car_order_t *s); // R: number of our last `27 01`
uint32_t co_radio_number(const car_order_t *s);   // the number the radio holds (see the rules above)
uint8_t co_queue_len(const car_order_t *s);
uint8_t co_expected_titles(const car_order_t *s);
bool co_busy(const car_order_t *s);               // an order is running (commands or titles pending)

#endif
