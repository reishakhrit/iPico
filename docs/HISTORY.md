# Project history

This is the full timeline of the project, from the first probe firmware to the first release candidate. The stage dates are the dates in the project notes (HANDOFF.md); the version dates are the dates of the commits.

| Date | Stage or version | What was done |
| --- | --- | --- |
| 2026-11-11 | Start | The project document: the requirements, the choice of the Pico 2 W, and the decision that the phone connects over Bluetooth, not over USB. |
| 2026-11-13 | Stage B, version 0.0 | Probe firmware for the radio, before the hardware was available (commit `58515d1`). |
| 2026-11-18 | Stage C1, version 0.1 | The first firmware on the board: a hello program with a UART log. |
| 2026-11-23 | Stage F, version 0.2 | The universal probe firmware `probe_uni`: iPod and PL2303 modes, a console, one flash for all tests. The first car trip did not pass the first gate. |
| 2026-11-24 | Gate G1 passed, version 0.3 | The radio shows the name of the current song. Next and previous from the car work, with a Mac as the phone. Play and pause follow. |
| 2026-11-25 | Version 0.4 | Entering the flash mode over the Pico's own USB port, so that flashing does not need the button. |
| 2026-12-02 | Stage O, version 0.5 | Sound over Bluetooth (SBC) to the audio output on the Pico Audio Pack. |
| 2026-12-03 | Version 0.6 | AAC works. The decoder is the FFmpeg fixed-point decoder. The iPhone's AAC stream peaks at 256 kbit/s. |
| 2026-12-03 | Version 0.7 | A build before the final tests. |
| 2026-12-04 | Version 0.8 | Firmware build with Georgian track names, a deferred title reply, a larger buffer and a crash log in flash. Not a release candidate. |
| 2026-12-05 | Licence | The project's own code is licensed under MIT; the third-party licences are checked. |
| 2026-12-06 | Build 0.9 (no tag) | Test build: the phone volume read from the source, the AMS queue logging, and the makeup gain behind a build switch (off). |
| 2026-12-07 | Decisions | The log levels; the phone volume adjustment; the README volume section. |
| 2026-12-08 | Version 1.0-rc1 | The first release candidate (tag `v1.0-rc1`, commit `6e0ad76`). The code freeze starts. |

The later decisions and the test results are in the project's issue tracker and in the detailed pages of the project documentation.
