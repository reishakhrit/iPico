# iPico

![Head unit display of a MINI Countryman R60 in iPod mode; the title line shows "Spotify", the title the Spotify app sends during an advertisement](docs/images/readme-dashboard.jpg)

*The head unit display of a MINI Countryman R60 in iPod mode, photographed during a test with the box connected. The title line shows "Spotify", the title the Spotify app sends during an advertisement, not a track name. The box passes the track information of the iPhone to the head unit display.*

iPico is a small box that lets the stock head unit of a MINI Countryman R60 (2012) play music from an iPhone. It uses a Raspberry Pi Pico 2 W and a Pimoroni Pico Audio Pack.

The box does three things:

- **Track titles.** The firmware reads the artist, album and track names of the music playing on the iPhone and sends them to the head unit, as an iPod would. The end-to-end test with an iPhone in the car is not yet recorded in the repository.
- **Steering wheel buttons.** Next, previous and play/pause work from the steering wheel and from the head unit.
- **Sound.** The iPhone sends its audio over Bluetooth (A2DP). The box sends it to the head unit's AUX input.

This is a hobby project, not a product. It is published so that other owners of the same car can build one.

## Why this project exists

As far as the author knows, no ready-made device does this. The USB and AUX adapters the author tried took only power from the USB socket. The others were plain receivers. The author found no such device from Apple or from BMW/MINI. So the only way to get track names, steering wheel control and sound together was to build one. The result is a small box on a Pico 2 W, with two cables: one to the car's USB socket and one to the AUX input. The project is open, so that anyone with the same car can check, change or build on it.

This project is not affiliated with Apple or BMW/MINI. Product names are used only to describe compatibility. "iPod mode" is the name of a head unit feature.

## Status and limits

- The firmware is built for the Raspberry Pi Pico 2 W (the default board in `env.sh` and `firmware/probe/CMakeLists.txt`). The Bluetooth stack (BTstack) is under a general non-commercial licence from BlueKitchen. Raspberry Pi grants an additional licence for use with its own hardware (Pico W and Pico 2 W). The wireless driver (CYW43) has its own non-commercial terms and a Raspberry Pi licence. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Tested so far with one MINI Countryman R60 (2012) and one iPhone.
- Bluetooth calls (HFP/HSP) are not supported. The box only receives audio. The phone's microphone is not used.
- Music starts with the head unit's Play button. By default the box does not start playback by itself (autoplay is off; `bt autoplay on` makes the box send Play when iPod mode is switched on).
- The main codec is AAC-LC, decoded by an FFmpeg-based fixed-point decoder. AAC is offered by default (`PROBE_AAC_DEFAULT` is 1). The iPhone offers one AAC profile (MPEG-2 AAC LC, 44.1 kHz, stereo, up to 256 kbit/s). SBC is the fallback: if AAC fails (the phone refuses or the decoder does not start), the box uses SBC until reboot or `aac on`. See [docs/aac.md](docs/aac.md).

## Hardware

| Part | Notes |
|---|---|
| Raspberry Pi Pico 2 W | With pin header. The firmware is built for this board. |
| Pimoroni Pico Audio Pack (PIM544) | Stereo DAC with a 3.5 mm jack. It plugs onto the Pico. |
| USB cable, A to micro-B, with data lines | From the car's USB socket to the Pico's USB port. |
| 3.5 mm AUX cable | From the Pack's jack to the car's AUX input. |
| USB-UART adapter (optional) | Only for reading the log over a cable. The log can also be read over Bluetooth. Check that its logic level is 3.3 V before you connect it. |

The box takes its power from the car's USB socket.

### Wiring

Most connections are made by the Pack itself. The firmware uses these pins:

```text
Pico 2 W pin      Function                         Connected to
GP9               I2S data (DATA)                  Pico Audio Pack
GP10              I2S bit clock (BCK)              Pico Audio Pack
GP11              I2S word clock (LRCK)            Pico Audio Pack
GP22              Pack MUTE (output, set by `amp 0|1|z`)  Pico Audio Pack (meaning of 0/1 on the Pack not verified here)
GP0 (UART0 TX)    Log and console, 115200 baud    USB-UART adapter RX (optional)
GP1 (UART0 RX)    Console input                    USB-UART adapter TX (optional)
GND               Ground                           USB-UART adapter GND (optional)
USB connector     To the head unit                 Car USB socket (USB A to micro-B cable)
Pack jack         Audio out                        Car AUX input (3.5 mm cable)
```

Check the orientation of the Pico on the Pack before you power it. The connector has no key, and a board turned by 180 degrees gives no sound.

## Enclosure

There are two options.

1. **The design in this repository.** The 3D models are in `hardware/enclosures/printable/`: `case_lower.stl` and `case_upper.stl`. The picture is `hardware/enclosures/printable/case.png`. The files are licensed under the MIT License, like the rest of the project.

   ![Printable enclosure](hardware/enclosures/printable/case.png)

2. **A ready design by another author.** The Printables model [Pico Audio Case](https://www.printables.com/model/636010-pico-audio-case) by eaftechguy is licensed under CC BY 4.0 (Creative Commons Attribution 4.0). It is not part of this repository and its files are not copied here.

## Build and flash the firmware

### Build

You need:

- the Pico SDK version 2.3.1, with its submodules, in a folder of your choice;
- the Arm GNU toolchain 14.2 (arm-none-eabi);
- CMake and make.

The build reads two paths from `env.sh`: `PICO_SDK_PATH` and `PICO_TOOLCHAIN_PATH`. They point to `$HOME/pico/pico-sdk` and to a macOS toolchain folder. Change them if your folders are different.

From the repository root:

```bash
source env.sh
cmake -S firmware/probe -B firmware/probe/build
make -C firmware/probe/build probe_uni
```

The release target is `probe_uni`; its firmware file is written to `firmware/probe/build/probe_uni.uf2`. The build only of this target is needed; building all targets with `make -C firmware/probe/build` fails for the four variant targets. The build was run on macOS. Linux and Windows were not tested.

### Flash (BOOTSEL)

The Pico is flashed by copying a `.uf2` file to it, like a USB drive.

1. Unplug the Pico. Hold the BOOTSEL button and plug it into the computer's USB port. Release the button.
2. A drive named `RP2350` appears.
3. Copy `firmware/probe/build/probe_uni.uf2` to that drive. The Pico restarts with the new firmware.

On macOS, the command is:

```bash
cp firmware/probe/build/probe_uni.uf2 /Volumes/RP2350/
```

On Linux and Windows, copy the file to the `RP2350` drive with the file manager. The mount point or drive letter depends on the system. These steps were not tested.

Once the firmware runs, you can enter BOOTSEL mode without the button. Send the `bootsel` command over the console (see below). Over Bluetooth, `tools/.venv/bin/python tools/blelog.py --once 8 bootsel` does the same (see the Log and console section).

## Log and console

The firmware writes a log and accepts console commands. Two ways to connect:

- **Over a USB-UART adapter.** Connect it to GP0, GP1 and GND, and open the port with a serial terminal. On macOS, with picocom (installed separately):

  ```bash
  picocom -b 115200 -g logs/2026-12-06-test.log /dev/cu.usbmodem<number>
  ```

  Replace the port name with yours. The `logs/` folder is ignored by git.

- **Over Bluetooth LE.** Run `tools/blelog.py` in a virtual environment with the `bleak` package installed:

  ```bash
  python3 -m venv tools/.venv
  tools/.venv/bin/pip install bleak
  tools/.venv/bin/python tools/blelog.py
  ```

  The script finds the device named "MINI iPod", shows the log and sends what you type as console commands. Ctrl+C exits. The first time, macOS asks for Bluetooth permission for the terminal.

### Log levels

The levels are cumulative: each level prints everything the level below it prints. The default is 0 (car).

| Level | What it prints | Who uses it |
| --- | --- | --- |
| 0 (default) | Faults and replies: `ERROR AAC` lines (the phone refused the parameters, or the decoder did not start); `USB ERROR`; `LOG OVERFLOW`; `MARK WATCHDOG` lines and the recorder's `REC` lines; `MARK` lines with the words `error`, `failed`, `rejected` or `overflow` outside quotes; an ATT status other than `0x00`; the first failure of an automatic connection retry; the end of the volume ramp for any reason except `done`; a volume baseline with `fallback=1`; the `CRASHLOG` records printed at boot; `USB TX QUEUE FULL, report dropped`; the `MARK` lines that report a failed action: `MARK A2DP AAC: Endpoint not created`, `MARK A2DP AAC: decoder did not start`, `MARK A2DP codec selection: AAC phone parameters are not suitable, use SBC`, `MARK A2DP codec selection: phone does not have a suitable endpoint`, `MARK BT no AMS service on iPhone`. Also the boot banner, the `LOGLEVEL` line, and the replies to typed commands (`CMD`, `STATUS`, `HELP`, `REC`, `RULE`, `DESC`, `SCAN`, `PINS`, `P22`, `META`). | Normal use in the car |
| 1 | Level 0 plus the events: connections and disconnections (`MARK A2DP`, `MARK BT`), the phone volume (`MARK AMS phone volume`), track titles and artists (`MARK BT AMS`), button commands (`MARK CTRL`), the volume ramp start and steps and its `done` stop, decoded iAP lines (identical consecutive polls are collapsed into one line with a count), the 60-second summary (`STAT summary`, which includes the underrun and overrun counts), the `BOOT` lines of the start-up script, the status lines `A2DP stream=...` and `BT state=...` (printed by `bt status`), and the USB HID class requests that the box does not support (`USB HID class request ... -> STALL`). | A bug report: attach a level 1 log |
| 2 | Level 1 plus the box's own lines: byte dumps (`{` and `}`), the detailed `STAT` lines (`STAT radio`, `STAT ring`, `STAT AAC decoder`, `STAT total`), `alive`, `AACDBG`, `USB` lines, `AUDIO` status. At level 2 every decoded iAP line is printed, without collapsing. | The team, on request |

Set the level with `log level 0|1|2`. The box confirms it with `CMD ok log level=N` and then prints `LOGLEVEL n (car|field|bench)`. The `LOGLEVEL` line is also printed at every Bluetooth LE subscription.

### Flight recorder and crash log

- The flight recorder is on by default. It takes the level 1 events before the output filter, so a crash dump keeps the events even when the output level is 0. Its text ring is 16 KB in RAM. The code comment estimates that this holds about 290 seconds of events; this estimate has not been measured on a long drive.
- The flash crash log keeps the newest 3540 bytes of that text. The size is the sector payload (4016 bytes) minus the record header (476 bytes), see `firmware/probe/rec.c`.
- `rec` prints the recorder. `crashlog` lists the flash records; `crashlog N` shows record N; `crashlog clear` erases them.
- At every Bluetooth LE subscription the box first prints `LOGLEVEL n`, then a `---- replay of the last 4 KB follows ----` line, and then the replayed history. A replay is not new events.

### What to send with a bug report

Send the log from `tools/blelog.py` at level 1, and the output of `rec` after the reset. Send a level 2 log only when the team asks for it. Add the output of `status`: it prints the version, the build date and time, and the free heap.

### Useful console commands

Type `help` for the full list.

- `status` shows the state of the box (version, build, free heap, phone volume).
- `log level 0|1|2` sets the log level (see above).
- `mode ipod|pl2303|combo` selects the USB mode.
- `reconnect [ms]` disconnects and reconnects the USB device. The default delay is 1000 ms; the value is limited to 100-10000 ms.
- `bootsel` restarts the Pico in BOOTSEL mode.
- `rule`, `boot` and `pid`/`serial` set reply rules, the start-up script and USB identity.

## Volume

- After the first phone connection since the Pico started (after power on, a watchdog reset or a BOOTSEL reset), the box adjusts the phone's volume once. It sends the AMS VolUp and VolDown commands to the iPhone until the volume is about 90 % (900 permille). The next command is sent at least 5 seconds after the previous one. The run stops after 24 commands or 2 minutes at most. The car's volume control is not changed.
- The adjustment runs again only after the Pico is reset, that is after it loses power, after a watchdog reset, or after a BOOTSEL reset. The flag is in RAM and every reset clears it (`firmware/probe/bt.c`). Changing the phone volume later does not start a new adjustment until the next reset.
- The box reads the phone's volume over AMS (`AMS_PLAYER_VOLUME`, `firmware/probe/ams.h`); each change is logged as `MARK AMS phone volume=<n> permille`, and `status` prints the last value.
- A refused command is retried twice; three accepted commands without a change of the volume stop the run. The log shows the start, the steps and the stop reason (`MARK VOL ramp start`, `MARK VOL step`, `MARK VOL ramp stop reason=...`).
- AVRCP is off in the release image (`PROBE_AVRCP_ABSVOL` 0; `MAX_NR_AVRCP_CONNECTIONS` 0 in `firmware/probe/btstack_config.h`).
- Console `vol 0..100` sets the box's own software gain (100 is unchanged, the default). It does not change the phone's volume. `vol auto` is not in the release build (PROBE_MAKEUP_GAIN=0).
- Not verified yet: whether the iPhone reports and follows these commands on the release candidate in a car, and whether the 90 % level is reached there. The 90 % target and the 5 seconds were chosen by the team and are not yet measured in the car.

## Tests

The host tests run on a Mac without the Pico:

```bash
zsh tools/run_tests.sh
```

The script builds and runs the tests in `firmware/probe/tests/`, and prints one `OK` or `FAIL` line per test. It exits with 0 only if all tests pass. It needs a C compiler (`cc`) and `python3`.

## License

The code and documents written for this project are released under the MIT License. See [LICENSE](LICENSE).

The firmware also contains or is built with third-party code under other licenses: the Pico SDK (BSD 3-Clause), TinyUSB (MIT), BTstack and the CYW43 driver (both with Raspberry Pi terms), and the FFmpeg AAC decoder (LGPL 2.1 or later). The full texts and the source locations are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
