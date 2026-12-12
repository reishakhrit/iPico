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
| 6 | Previous button from the car, track position 3001 ms, not the first track | two AMS previous presses (restart, then previous track); position 3000 ms or first track: one press (host: `test_ams`, `ams_prev_presses`) | host; bench: wheel previous button after 5 s of a track |
| 7 | Previous button from the car, track position 0 to 3000 ms | one press: previous track | bench |
| 8 | Radio sends PlayControl codes 0x03, 0x04 (next, previous) and 0x08, 0x09 | `MARK CTRL track <n>` in the level 1 log; the phone changes track | bench: level 1 log during the wheel next and previous buttons |
| 9 | Audio anomaly (`MARK AUDIO anomaly`) with stream gaps | the `STAT radio` lines show the gaps (`pauses>50 ms`, `interval-us max`) at level 2 | car: level 2 log during the drive; the cause (phone, link or box) is not known yet |
| 10 | Seek codes 05, 06, 07 with the play state 0 and notifications on (77cd83d) | ACK 00, 27 04, 27 00 (host: `test_ext`, state-0 block); with notifications off: ACK only | host; bench: case A with the state 0 after the reboot |
| 11 | D (volume run, bench): preconditions D0.1 to D0.7 before EVERY run: music paused; phone volume <= 290 (status); reboot with `rec test hang` and reconnect; log level 2 from the first connect; `radio 00 05` and `radio 04 00 26 01` right after the reconnect; the Toggle `radio 04 00 29 01` 3 s after the ramp start (first `MARK BT command to phone 5`); pass = more `MARK VOL step` after the toggle and `stop reason=done`, fail = `other-command` | `tools/test_bench_ipico190.sh` (step D), one long BLE session with a timed watcher | bench (owner or lead confirms the pause) |
| 12 | seekreply pos (default): 05, 06, 07 with notifications on: ACK, then 27 04 only (host: `test_ext`, seekreply block) | host; bench: radio 04 00 29 05 after `seekreply pos` |
| 13 | seekreply stop: 05 → 27 02, 06 → 27 03, 07 → the code of the last direction (host: `test_ext`) | bench: `seekreply stop`, then radio 04 00 29 05 and 06, quote the 27 lines. The case "no direction seen yet" (no stop code after 07) is not covered by the host test: the direction is static and the earlier tests set it |
| 14 | seekreply both: 05 → 27 02 then 27 04; 06 → 27 03 then 27 04; unknown mode refused (host: `test_ext`) | bench: `seekreply both`, then radio 04 00 29 05 |
| 15 | Open item (no test yet): the AMS PlaybackInfo handler (bt.c:235-237: ext_set_pos and ext_set_state) writes no log line, so the box's play state and the position from the phone cannot be seen in a log, nor how often the phone sends them. The 1 Hz position frames between updates come from ext_tick (ext.c). Needs: a log line on the handler (a firmware change, decided by the team) and a bench run that counts the updates | bench, after a log line exists: play, pause, seek on the phone; count the updates and quote them |
| 16 | Review 2, seekreply (bench after the fix): stop: 05 → ACK only; 07 → 27 02 after FF; 06 then 07 → 27 03; second 07 → ACK only. both: 05 → ACK, 27 04; 07 → 27 02, 27 04. pos: 05, 07 → ACK, 27 04 (host: `test_ext`, review-2 block) | bench: quote the frames per mode after the fix (state 1: radio play 0A) |
| 17 | Review 2, car Previous queue (host: `test_ams`, prev_follow_*): a two-press Previous while none is pending sends one and queues one; while one is pending both presses are queued (none sent now); the queue is cleared on disconnect; only a completed Previous takes one from the queue; the queue saturates at 8 | bench after the flash: two Previous presses at >3 s and one right after a track change, with the title before and after each press (see the Prev redo) |
| 18 | Phone pauses by itself (incoming call or own pause) and later resumes, with no radio command in between (IPICO-190; log of 12 Dec, 1073–1177 s: AMS state 0, then state 1 with no `MARK CTRL`). Pass: the track index (`27 01`) and the title stay the same; the position goes on from the phone's value and is not reset to 0 by the pause or the resume; the pause and the resume write no `MARK CTRL` and no `MARK BT command` line | bench or car: play a track to about 60 s, pause on the phone, wait 30 s, resume on the phone; quote the `STAT ams playback` lines and the `27 01` and `27 04` frames before and after. Host test: none yet (the position counter is in ext.c) |
