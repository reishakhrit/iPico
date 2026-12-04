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
