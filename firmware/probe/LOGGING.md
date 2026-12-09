# Logging

The box writes a text log and accepts console commands. The log has three levels. The default level is 0, which is the normal level in the car.

## The three levels

The levels are cumulative: each level prints everything the level below it prints.

| Level | What it prints | Who uses it |
|---|---|---|
| 0 (default) | Faults and replies: errors, refused or failed connections, failed actions, watchdog resets, log overflow, the boot banner, and the answers to typed commands | Normal use in the car |
| 1 | Level 0 plus the events: connections, the phone volume, track titles and artists, button commands, the volume adjustment steps, the decoded iPod protocol lines (repeated identical lines are collapsed into one line with a count), and a 60-second summary | A bug report: attach a level 1 log |
| 2 | Level 1 plus the box's own detailed lines: byte dumps and the detailed statistics | The team, on request |

Set the level with the console command `log level 0`, `log level 1` or `log level 2`. The box confirms the new level.

## How to send a useful log

1. Set the level to 1 (`log level 1`) before the drive or the test.
2. Keep the log from the helper script [tools/README.md](../../tools/README.md) (the file is written in the `logs/` folder).
3. If the box has been reset, also send the output of the recorder command `rec`, and the output of `status`.

Level 2 files are large. Send them only when the team asks for them.

## The recorder and the failure log

- The flight recorder is on from the start. It keeps the level 1 events in memory, so that a crash keeps the events even when the log level is 0. The memory keeps about 290 seconds of events (an estimate from the code comments, not measured on a long drive).
- The failure log in flash keeps the newest part of that text. It is shown with `crashlog`.
- `crashlog clear` erases the failure log.

## Replay

When a Bluetooth LE client connects, the box first prints its level and then replays the last 4 KB of the log, marked with a line `---- replay of the last 4 KB follows ----`. The replayed lines are old lines, not new events.

## Notes

- Lines that are not known to the level rules are printed at level 2 only, so that new lines do not appear in the car log by accident.
- The level of every log line in the firmware is listed in `firmware/probe/tests/log_catalog_expected.tsv`.

See also [VOLUME.md](VOLUME.md) for the volume adjustment lines.
