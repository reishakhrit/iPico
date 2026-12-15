# Test cases that cannot yet be checked by autotest

## B4. Choice of “phone or Mac” with two BLE connections (bt.c)

State: candidates `cands[2]`, `cand_deadline`, `log_con`, `con`; timeout `CAND_WAIT_MS` = 1000 ms.
Expected log lines per `bt.c` (`log_line`).

| # | Scenario | Expected output | Who should check |
|---|----------|---------------------|----------------|
| 1 | Phone (0x0040) and Mac (0x0041) connected in a row, phone first, Mac second, both unsubscribed; phone is being encrypted (paired) | `con`=0x0040, `st`=ST_W4_ENCRYPTION, "encryption enabled, looking for AMS" after encryption; Mac stays in `log_con` with `log_sub`=false and the line "link 0x0041: log (phone already found)"; `cands` is empty. | host (after extraction) / hardware |
| 2 | Mac (0x0041) connected first, phone (0x0040) second; phone is being encrypted | same as in 1: `con`=0x0040, Mac — log; roles do not depend on connection order | host (after extraction) / hardware |
| 3 | Mac is already subscribed to the log (SPP connected, `log_con`=0x0041, `log_sub`=true), phone connects later | phone goes to candidates, becomes `con` when encrypted; `log_con` does not change; the Mac log line has no repeated “log” | host (after extraction) / hardware |
| 4 | One link (phone only), encryption does not arrive | after 1000 ms `bt_task` sets `con`=phone, `sm_request_pairing`, line "link 0x.... — phone, encryption request"; `cands` are empty | host (after extraction) / hardware |
| 5 | One link (Mac only), log subscription comes before 1000 ms | link goes to `log_con` on `GATTSERVICE_SUBEVENT_SPP_SERVICE_CONNECTED`; after 1000 ms it is not counted as a candidate (`cands` is already cleared); `sm_request_pairing` is not called. | host (after extraction) / hardware |
| 6 | Candidate is closed until clarified (DISCONNECTION_COMPLETE for 0x0040 while it is in `cands`) | line "link 0x0040 closed until clarified (reason ...)"; `cands` slot freed; second candidate unaffected | host (after extraction) / hardware |
| 7 | Both candidates are closed pending clarification. | both slots are free, `con` and `log_con` are not set; the next link again becomes a candidate | host (after extraction) |
| 8 | B4 regression (original situation): Mac and phone connected almost simultaneously at launch | `AMS connected` in the log (`MARK BT AMS connected`) in each of the 10 launches in a row | hardware (10 reboots, B4) |

Notes for the host test:
- Logic cannot be checked on the host without extracting it: `bt.c` pulls in BTstack, cyw43 and dozens of functions, while `cand_*` and `cands` are static.
- Recommendation to the developer: make the selection of "phone or Mac" in a pure function (for example, candidate status and transitions on events: connection, encryption, subscription, disconnection, timeout) without calling BTstack; then cases 1–7 are written as a normal test in `tests/test_bt_cand.c`.

## C1. Car bugs of 2026-12-11 (IPICO-190): radio buttons and the volume run

Host tests (run by `tools/run_tests.sh`) cover the pure parts. The wiring in `bt.c` and the real radio are checked on the bench or in the car.

| # | Scenario | Expected | Who should check |
|---|----------|----------|------------------|
| 1 | Volume run in progress; another party sends VolUp (AMS id 5) or VolDown (6) | the run stops with reason `other-command`; no further command (host: `test_vol_ramp`, `test_volume_command_during_run_stops`) | host |
| 2 | Volume run in progress; Play (0), Pause (1) or Toggle (2) arrives from a car button or autoplay | the run continues and is done at 895 in 7 steps from 458 (host: `test_transport_command_during_run_does_not_stop`) | host |
| 3 | `bt.c` passes the AMS command id to the ramp: `vr_feed(VR_EV_OTHER_CMD, <id>)` in the remote command path (`bt.c` lines near 203 and 645) | the id of the command the phone reports, not 0 | bench: log at level 1 with a car button during a run (`MARK VOL ramp stop reason=...` is printed only for stops) |
| 4 | Radio sends PlayControl 0x05, 0x06 or 0x07 (fast forward and rewind) with notifications on and playing | ACK 00 (`04 00 01 00 00 29`), then at once `27 04` (position) (host: `test_ext`, PlayControl block) | host; bench: radio shows FF/REW while the box is connected |
| 5 | Radio sends PlayControl 0x07 with notifications off | ACK only | host |
| 6 | Standard Previous (IPICO-191 rule, on master): the radio's Previous (PlayControl 04/09, 'to the start of the track') is decided by the phone's position, with no second press. Position 3.5 s or more: one AMS Previous, the phone restarts the track. Under 3.5 s with no phone-side switch: nothing is sent. A select of the track before (index R-1) sends one AMS Previous under 3.5 s and two from 3.5 s on (the first restarts, the second goes back). The box keeps no press window (host: `test_ams` plan_case table; `test_car_order` replays of ble-190311) | bench: radio Previous at about 1 s into a track (expect no AMS command), then radio Previous at about 5 s into a track (expect one AMS Previous, restart); quote `MARK CTRL` and `MARK BT command to phone 4` and the title before and after each press. Not run yet: no bench or car run on a9d7982 |
| 8 | Radio sends PlayControl codes 0x03, 0x04 (next, previous) and 0x08, 0x09 | `MARK CTRL track <n>` in the level 1 log; the phone changes track | bench: level 1 log during the wheel next and previous buttons |
| 9 | Audio anomaly (`MARK AUDIO anomaly`) with stream gaps | the `STAT radio` lines show the gaps (`pauses>50 ms`, `interval-us max`) at level 2 | car: level 2 log during the drive; the cause (phone, link or box) is not known yet |
| 10 | Seek codes 05, 06, 07 with the play state 0 and notifications on (77cd83d) | ACK 00, 27 04, 27 00 (host: `test_ext`, state-0 block); with notifications off: ACK only | host; bench: case A with the state 0 after the reboot |
| 11 | D (volume run, bench): preconditions D0.1 to D0.7 before EVERY run: music paused; phone volume <= 290 (status); reboot with `rec test hang` and reconnect; log level 2 from the first connect; `radio 00 05` and `radio 04 00 26 01` right after the reconnect; the Toggle `radio 04 00 29 01` 3 s after the ramp start (first `MARK BT command to phone 5`); pass = more `MARK VOL step` after the toggle and `stop reason=done`, fail = `other-command` | `tools/test_bench_ipico190.sh` (step D), one long BLE session with a timed watcher | bench (owner or lead confirms the pause) |
| 12 | seekreply pos (default): 05, 06, 07 with notifications on: ACK, then 27 04 only (host: `test_ext`, seekreply block) | host; bench: radio 04 00 29 05 after `seekreply pos` |
| 13 | seekreply stop: 05 → 27 02, 06 → 27 03, 07 → the code of the last direction (host: `test_ext`) | bench: `seekreply stop`, then radio 04 00 29 05 and 06, quote the 27 lines. The case "no direction seen yet" (no stop code after 07) is not covered by the host test: the direction is static and the earlier tests set it |
| 14 | seekreply both: 05 → 27 02 then 27 04; 06 → 27 03 then 27 04; unknown mode refused (host: `test_ext`) | bench: `seekreply both`, then radio 04 00 29 05 |
| 15 | Open item (no test yet): the AMS PlaybackInfo handler (bt.c:235-237: ext_set_pos and ext_set_state) writes no log line, so the box's play state and the position from the phone cannot be seen in a log, nor how often the phone sends them. The 1 Hz position frames between updates come from ext_tick (ext.c). Needs: a log line on the handler (a firmware change, decided by the team) and a bench run that counts the updates | bench, after a log line exists: play, pause, seek on the phone; count the updates and quote them |
| 16 | Review 2, seekreply (bench after the fix): stop: 05 → ACK only; 07 → 27 02 after FF; 06 then 07 → 27 03; second 07 → ACK only. both: 05 → ACK, 27 04; 07 → 27 02, 27 04. pos: 05, 07 → ACK, 27 04 (host: `test_ext`, review-2 block) | bench: quote the frames per mode after the fix (state 1: radio play 0A) |
| 18 | Phone pauses by itself (incoming call or own pause) and later resumes, with no radio command in between (IPICO-190; log of 12 Dec, 1073–1177 s: AMS state 0, then state 1 with no `MARK CTRL`). Pass: the track index (`27 01`) and the title stay the same; the position goes on from the phone's value and is not reset to 0 by the pause or the resume; the pause and the resume write no `MARK CTRL` and no `MARK BT command` line | bench or car: play a track to about 60 s, pause on the phone, wait 30 s, resume on the phone; quote the `STAT ams playback` lines and the `27 01` and `27 04` frames before and after. Host test: none yet (the position counter is in ext.c) |
| 19 | Phone resumes by itself (A2DP stream started, no command from the radio), and the radio's Toggle (PlayControl 01) arrives 0.3 s later: the Toggle is dropped as an echo, no `MARK BT command to phone 2`, the phone keeps playing (IPICO-190, toggle_is_echo, window 2000 ms; host: `test_ams`, toggle_is_echo block) | host (window logic); bench or car: pause on the phone, then start the phone's playback by itself, press Toggle on the radio 0.3 s later; the phone must keep playing and the log must show `MARK CTRL toggle 1` without `MARK BT command` |
| 20 | Power-on Toggle: music paused on the phone, no stream event within 2000 ms of the radio Toggle (about 12 s after boot): the Toggle is sent (`MARK BT command to phone 2`), the phone starts playing (`state=1`) (host: `test_ams`, toggle_is_echo with a stream event 12000 ms before: not an echo) | bench or car: reboot, paused music, radio Toggle at about 12 s; quote the `MARK BT command` line and the state change |
| 21 | User play/pause press while playing: the radio Toggle with no stream event in the last 2000 ms is sent (`MARK BT command to phone 2`), and the phone pauses (`state=0`) (host: `test_ams`, toggle_is_echo with has_stream false) | bench or car: play on the phone, press Toggle on the radio; quote the `MARK BT command` line and the state change |
| 22 | Ignored back select (IPICO-190 / IPICO-191): the radio selects the track before (`04:0037`) within 0.5 s after our `27 01`; the board sends no AMS command and logs `MARK EXT back select ignored: 27 01 with number N again`, then sends `27 01` with its own number (host: `test_car_order`, ignored flag and 27 01 number, delta 0 to 500 ms; the log text and level by `test_log_catalog`; the log line itself in `bt.c` `order_apply` is not run on host) | bench or car: radio selects the track before within 0.5 s of a track change (for example the second Previous of a double press); quote the `MARK EXT back select ignored` line, the `27 01` after it, and the `MARK BT command to phone` lines around it; expect no AMS command for the ignored select |

## C2. Phone calls: ANCS and the radio's Toggle (IPICO-196)

Host tests (`tests/test_ancs.c`, run by `tools/run_tests.sh`) cover the call table in `ancs.c`. The subscription, the STAT lines and the gate in `bt.c` run only on the phone.

| # | Scenario | Expected | Who should check |
|---|----------|----------|------------------|
| 1 | Notification Source value of an incoming call (EventID 0 added, category 1): the call is kept, the table is not empty (host: `test_ancs`, incoming call added and removed) | host |
| 2 | The call is removed (EventID 2, category 1): the table is empty again (host: `test_ancs`) | host |
| 3 | Active Call (category 12) added and removed: the call is kept while it is on the phone (host: `test_ancs`, active call block) | host |
| 4 | A call that was running before the board subscribed (EventFlags bit 2, PreExisting set): kept like any added call (host: `test_ancs`, PreExisting block) | host |
| 5 | Modified call (EventID 1): kept once, no duplicate; a modified call that is not known is added (host: `test_ancs`, modified block) | host |
| 6 | Notifications of other categories (0, 2, 4, 10, 11, 13, 200): the table does not change; a removal of a non-call notification with the same UID does not end a call (host: `test_ancs`, other categories block) | host |
| 7 | More than four calls: the oldest is replaced; a phone disconnect clears the table (host: `test_ancs`, full table and reset blocks) | host |
| 8 | Subscription to ANCS Notification Source (`MARK BT ANCS subscribed to Notification Source`) after encryption; the line `MARK BT ANCS subscription failed: ...` with the reason when the service, the characteristic or the write fails; the connection goes on to AMS in both cases | bench: phone connects, log level 1; quote the ANCS line and the AMS lines after it |
| 9 | Call is ringing on the phone while the radio sends Toggle: the Toggle is not written (`STAT ANCS call active: command 2 (Toggle) not sent`), no `MARK BT command to phone 2`; after the call ends the Toggle is sent again | bench or car: call the box's phone from another phone, press Toggle on the radio while ringing; then after the call press Toggle again; quote the `STAT ANCS` and `MARK BT command` lines |
| 10 | The phone connects during a running call (PreExisting Active Call notification) and the radio sends Toggle: Toggle is not written; with an empty table (no call) the power-on Toggle (CASES.md C1 case 20) is still sent | bench or car: start a call on the phone, then connect the box (or reboot it); quote the `STAT ANCS` lines and the Toggle result; then the power-on check without a call |
| 11 | A volume command (VolUp or VolDown from the ramp) while a call is active: not written; the ramp counts it as refused (`MARK VOL command write failed` is NOT printed: the gate drops the command before the write, the ramp gets the refusal by `VR_EV_ACK`) | bench: a volume run during a call is not started or stops; quote the `STAT ANCS call active` line |
| 12 | Car order (Next or Previous) while a call is active: not written; the order ends by its own 6 s timeout (IPICO-197 path), the radio gets its final ACK | bench or car: track command during a call; quote `STAT ANCS call active` and the `MARK EXT` lines |
| 13 | ANCS Notification Source events and the AMS notifications run on the same connection; the AMS updates are not blocked by the call table (title and playback lines keep coming during a call) | bench: quote `STAT ams playback` and `MARK BT AMS` lines during a call |
| 14 | Desk check of the events the phone sends (ringing, answered, hold, resume, ended, a call already running before the board connects) with the owner's iPhone: `STAT ANCS` lines with event, flags, category and UID for each step; the category 12 and the PreExisting flag are the open points of the research (IPICO-196 comment 10304) | owner's phone, no car: start and end a call, hold it; quote the `STAT ANCS` lines in order |

## C3. Forget the device (IPICO-202): all link keys

Debug command `bt forget`, not part of the final scenario. The host tests do not reach `bt.c`; the check is on the bench.

| # | Scenario | Expected | Who should check |
|---|----------|----------|------------------|
| 1 | Pair the box with the phone, A2DP plays; `bt forget` on the console; "Forget the device" on the phone; reboot the box; the phone reconnects | one line `MARK BT pairing erased: all link keys (LE and Classic)`; the box does not play A2DP with the old key; a new pairing is needed (the phone shows the pairing request) | bench: quote the `MARK BT pairing erased` line and the pairing/A2DP lines after the reboot |
