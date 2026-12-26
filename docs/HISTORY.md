# Project history

This is the full timeline of the project, from the first probe firmware to the latest release. The stage dates come from the project notes; the version dates are the dates of the commits.

| Date | Stage or version | What was done |
| --- | --- | --- |
| 2026-11-11 | Start | The project document: the requirements, the choice of the Pico 2 W, and the decision that the phone connects over Bluetooth, not over USB. |
| 2026-11-13 | Stage B, version 0.0 | Probe firmware for the radio, before the hardware was available (commit `58515d1`). |
| 2026-11-18 | Stage C1, version 0.1 | The first firmware on the board: a hello program with a UART log. |
| 2026-11-23 | Stage F, version 0.2 | The universal probe firmware `ipico`: iPod and PL2303 modes, a console, one flash for all tests. The first car trip did not pass the first gate. |
| 2026-11-23 | Stages D, D3, E | Over USB-HID the radio answers "cable not supported". The radio needs a Y cable with a PL2303 bridge at 19200 baud. |
| 2026-11-24 | Gate G1 passed, version 0.3 | The radio shows the name of the current song. Next and previous from the car work, with a Mac as the phone. Play and pause follow. |
| 2026-11-24 to 2026-11-25 | Stage H | The iPhone is connected over Bluetooth LE with the Apple Media Service (AMS), without wires: the track names and the remote commands come from the phone. A watchdog for hangs on power dips. The track list is 10 tracks instead of 3000. Autoplay is off by default, so the radio's Play button starts the music. The first full run in the car. |
| 2026-11-25 | Version 0.4 | Entering the flash mode over the Pico's own USB port, so that flashing does not need the button. |
| 2026-12-02 | Stage O, version 0.5 | Sound over Bluetooth (SBC) to the audio output on the Pico Audio Pack. |
| 2026-12-03 | Version 0.6 | AAC works. The decoder is the FFmpeg fixed-point decoder. The iPhone's AAC stream peaks at 256 kbit/s. |
| 2026-12-03 | Version 0.7 | A build before the final tests. |
| 2026-12-04 | Version 0.8 | Firmware build with Georgian track names, a deferred title reply, a larger buffer and a crash log in flash. Not a release candidate. |
| 2026-12-05 | License | The project's own code is licensed under MIT; the third-party licenses are checked. |
| 2026-12-06 | Build 0.9 (no tag) | Test build: the phone volume read from the source, the AMS queue logging, and the makeup gain behind a build switch (off). |
| 2026-12-07 | Decisions | The log levels; the phone volume adjustment. |
| 2026-12-08 | Version 1.0-rc1 | The first release candidate (tag `v1.0-rc1`, commit `1be825a`). The code freeze starts. |
| 2026-12-14 to 2026-12-15 | After 1.0-rc1 | Radio rules for Previous and Next (IPICO-190, 191, 192); the order-command timeout (IPICO-197); the ANCS call table, with no radio Toggle or command to the phone during a call (IPICO-196); the firmware moved to `firmware/` (IPICO-201); the Bluetooth pairing only with the passkey, the phone chosen by AMS, and the advertising flags (IPICO-202, 203). |
| 2026-12-15 | Build of 15.12 | The firmware for the car check. The commit of this build is not recorded in the repository (unverified). |
| 2026-12-17 | Check in the car | The car check used a later build with the fixes above. Its version string was still 1.0-rc1. |
| 2026-12-17 | Version 1.0 | Release 1.0. The tag `v1.0` is on commit `fd44daa`; the file `ipico-1.0.uf2` was built from `fd44daa` on 17.12.2026. |
| 2026-12-22 | Version 1.1 | Fixes from the code audit of 17.12.2026: a track number from the radio outside the track list is ignored (IPICO-206); a serial frame too long to send is logged, and acknowledgements owed after leaving Extended mode are no longer sent (IPICO-210); the crash log tells early hangs apart and caps early records (IPICO-207); the recorder prints the magic value in the invalid-data line (IPICO-208); the jumps counter is removed from the STAT line (IPICO-209). Also: the `bootsel` console command is removed, the reboot into BOOTSEL at 1200 baud over USB stays (IPICO-211); the firmware version is 1.1 (IPICO-213). |
| 2026-12-26 | Version 1.2 | The Bluetooth code `firmware/bt.c` is split into modules in `firmware/bt/`; the behaviour does not change (IPICO-215). The firmware version is 1.2 (IPICO-223). |
| 2026-12-26 | Version 1.3 | The files `a2dp.c`, `iap.c`, `console.c`, `ext.c` and `pl2303.c` are split into modules in their own directories in `firmware/`; the behaviour does not change (IPICO-230, IPICO-231, IPICO-232, IPICO-233, IPICO-234). The firmware version is 1.3 (IPICO-240). |

The tag `v1.0-rc1` has the hash `1be825a` after the history cleanup of 08.12 (it was `6e0ad76` before), and the car check on 17.12 used a later build with the fixes above whose version string was still `1.0-rc1`.

The later decisions and the test results are in the project's issue tracker and in the detailed pages of the project documentation.
