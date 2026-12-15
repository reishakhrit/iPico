# Handoff to Claude Code: iPod controller for Mini Countryman R60

## Task
Music from the iPhone in a Mini Countryman R60 (2012, N16) with track names on the display of the stock radio (Mini Boost, a donor from a second-hand listing, probably US/CA), with steering-wheel control and normal sound. The stock BMW Y-cable is not available (only knock-offs without data lines are sold). We build a "box": the Raspberry Pi Pico 2 W presents itself to the radio as an iPod over USB, the phone connects to the box over Bluetooth (A2DP/AVRCP), and the sound goes to AUX through a PCM5102 DAC.

## Facts (observations of the owner)
- With an ordinary iPhone USB cable, the radio switches to iPod mode and shows "unsupported cable".
- CBT300-BMW adapter (label Yatour, seller: an online shop): AUX sound is present, there are no controls or names, in iPod mode "Insert USB".
- Knock-off Y-cables: the board has only 2 USB power contacts and 3 audio contacts, no data.

## Not confirmed.
- Radio transport from iPod to R60: USB-HID iAP1 or UART (BMWPyPod project uses UART for the 6FL option).
- Does the radio check the authenticity of the iPod? The ipod-gadget README says that it works only if the host does not check; tested on an AV receiver, not on a Mini; the author writes that it worked in his car, and does not name the brand.
- Track names over AVRCP on Pico 2 W (only volume is mentioned in the examples found).

## Owner's decisions
- Platform: Pico 2 W; spare option Pi Zero 2 W (a retailer does not have it in stock).
- First we check whether the Pico "gets along" with the car (probe, stage 2). Bluetooth and the DAC come after.
- The phone connects to the box via Bluetooth (an MFi cable is not available).
- The order was placed with a retailer: Pico 2W with Header and USB-UART module (Micro, CH343); pick-up details are in `private/notes.md` (not published). The logic level of the UART module (3,3 V) is not checked: check it before connecting.
- Enclosure: the choice is postponed (a bought box or printing to order); there is no 3D printer.

## First step: probe firmware (stage 2)
Pico connects to the head unit's USB socket (A–micro-B cable with data) and presents itself as an iPod. No phone is needed.
1. USB enumeration only: do not respond, see whether the radio switches to iPod mode and sends packets.
2. Log: each received packet to UART0 (GP0 TX, GP1 RX, GND; to be checked against the datasheet) as time and hex bytes. The board's USB is occupied by the radio, so the log goes over UART to the laptop through a USB-UART adapter. The adapter is powered from the laptop; only TX, RX and GND are connected to the Pico.
3. Minimal responses from the log: the general group of iAP commands (device identification, name), so that the radio goes further.
4. Sources: VID/PID and HID descriptors from https://github.com/oandrew/ipod-gadget (module g_ipod_hid), packet parsing of iAP from https://github.com/oandrew/ipod (Go; folders lingo-general, lingo-simpleremote, lingo-extremote, lingo-dispremote, lingo-audio; there is a trace). The contents of these files were not opened.

Gate G1: the radio starts the dialogue and does not reject the device. If the radio requires iPod authentication, stop and decide from the log whether it can be bypassed; otherwise option C (Tune2Air WMA1000 and a homemade 30-pin cable).

## What you need in the environment
Pico SDK (C/C++), CMake, arm-none-eabi-gcc, TinyUSB (part of the SDK), picotool. Board: Pico 2 W (RP2350). Hardware will be available after pickup (at least on Sunday).

## What to do first
1. Set up the Pico SDK project, build "hello" with output to UART0.
2. Read the ipod-gadget (g_ipod_hid) and ipod source code, and write down the required descriptors and the command sequence.
3. Propose a firmware probe plan and wait for confirmation before writing the code.

## Stage A - done (13.11.2026)
Environment and preparation without hardware. Raspberry Pi 4/5 is not used in the project; the MacBook is not connected directly to the head unit (its USB is host only).

- **Environment** (outside the project, in `~/pico/`): Arm GNU toolchain 14.2.rel1 (`~/pico/toolchain/`, unpacked from tar.xz, without sudo), Pico SDK 2.3.1 with all submodules (`~/pico/pico-sdk`), picotool 2.3.1 (Homebrew; When installing brew, it upgraded cmake to 4.5.0). Variables are in `env.sh`.
- **`firmware/hello/`** firmware: once per second writes to UART0 (GP0 TX, GP1 RX, 115200) the counter and the time since start; USB stdio is disabled. Builds without warnings; `picotool info` confirms RP2350, pico2_w, and UART0 on pins 0/1. Not yet checked on the board.
- **Interface document** `docs/iap-interface.md`: USB descriptors, HID reports, iAP packet format, General lingo and authentication, with references to the ipod-gadget and ipod source code (both under MIT).
- **Git**: GitHub repository (private until release); personal data in `private/` (in `.gitignore`).

Build:
```bash
source env.sh
cmake -S firmware/hello -B firmware/hello/build
make -C firmware/hello/build
```

Tested on hardware on 18.11.2026 (stage C1, see below).

## Stage B — done (13.11.2026): probe firmware without hardware
- **`firmware/`** — two firmware builds from the same code: a listen-only build (only listens) and a replying build (replies to General lingo as the ipod program). The Pico presents itself as an iPod: VID 05AC / PID 1297, configuration 1 — a "PTP" stub, configuration 2 "iPod USB Interface" (audio UAC1 + HID, 149 bytes, as in a real device). Log: UART0 (GP0), 115200 baud, through a 16 KB ring buffer without locking; TinyUSB debug level 2 goes to the same place; once every 5 s, the `alive` line with counters and log losses.
- HID reports in the log use the trace format of the ipod program: `<` from the radio, `>` to the radio. Markers for analysis: `MARK CONFIG_2_IPOD_SELECTED`, `MARK IDENTIFY …`, `MARK AUTH_IPOD_INFO_REQUESTED`, `MARK AUTH_IPOD_SIGNATURE_REQUESTED`, `MARK APPLE_VENDOR_40`, `LOG OVERFLOW`.
- The probe does not reply to request 0x1A (iPod authentication) — this is in fact how the ipod program behaves (its reply is not serialized; see `docs/iap-interface.md` §8). There is one difference from ipod: unknown FID tokens are confirmed with `00` instead of breaking the reply.
- Checked without the board: both targets build without warnings; `picotool info` shows RP2350, pico2_w, SDK 2.3.1, "0: UART0 TX"; `iap.c` tests on the Mac pass; `tools/iap_decode.py` correctly parses the test log `tools/tests/sample_probe.log`.

Build and checks:
```bash
source env.sh
cmake -S firmware -B firmware/build
make -C firmware/build
```
```bash
cc -std=c11 -Wall -Wextra -Wpedantic -I firmware firmware/iap.c firmware/tests/test_iap.c -o /tmp/test_iap && /tmp/test_iap
```
```bash
python3 tools/iap_decode.py tools/tests/sample_probe.log
```

## Draft of stage C (physical actions; to be planned after the message "board in hand")
1. Log connection: CH343 jumper set to 3,3 V; two wires: GP0 (Pico pin 1) → adapter RX, GND (pin 3) → adapter GND. RX of the Pico is not connected, and the adapter's power is not connected to the Pico.
2. On the bench: `hello.uf2` (BOOTSEL → copy the file) → lines in `picocom -b 115200 -g logs/<date>.log /dev/cu.<port>`.
3. On the bench: the listen-only build, Pico connected to the Mac → the enumeration appears in the log; macOS sees 05AC:1297.
4. In the car (laptop on battery): the listen-only build, then the replying build; record what the display shows; Parse the logs with `iap_decode.py`; the result and the decision on G1 are in `docs/probe-results.md`.

## Stage C1 — done (18.11.2026): hello on the board, log over UART
- Pico 2 W was flashed with `hello.uf2` by copying it to the `RP2350` drive (BOOTSEL mode).
- Log connection: CH343 module (`1a86:55d3`, "USB Single Serial", 3,3 V jumper) — yellow `RXD` → `GP0` (pin 1), orange `TXD` → `GP1` (pin 2), black `GND` → `GND` (pin 3). Pico is powered by a separate cable.
- macOS connected CH343 with a built-in driver: port `/dev/cu.usbmodem5ACC0548101`, the driver does not need to be installed.
- `picocom -b 115200 -g logs/<file>.log /dev/cu.usbmodem5ACC0548101` — lines `hello iPod probe: n=… t=… us` once per second. The log works.
- The micro-USB cable with the data is still one: checking probe with the host USB (Pico and CH343 simultaneously to the Mac or to car) requires the second.
- `logs/` in `.gitignore`.

## Stage C2 — done (19.11.2026): probe on the bench, host — Mac
- Pico (the listen-only build) and CH343 — via the hub to the Mac, log with `picocom -b 115200 -g logs/2026-11-19-probe-silent-mac.log /dev/cu.usbmodem5ACC0548101` (the port is the same as in C1).
- macOS sees the device: "iPod", Apple Inc., `05AC:1297`, version 3.10, Full Speed (12 Mbit/s), 2 configurations, available current 500 mA.
- The log has the whole enumeration: bus reset, Set Address, device descriptor, BOS (STALL, as intended), both configurations in full (the second is 0x95 = 149 bytes), strings 0/1/2, Get Configuration.
- **SET_CONFIGURATION macOS did not send** (`mounted=0`): macOS has no driver for such an "iPod", and it does not select the configuration. So HID and iAP cannot be checked on the Mac; this is expected, and the check will be done in the car.
- Every 5 s macOS sends the Apple vendor request `C0 45 0000 0000 len=4` (IN); the probe replies with 4 zeros. It is not clear what the request is. `MARK APPLE_VENDOR_40` did not appear.
- `alive` lines once every 5 s, `log_dropped=0`, no `LOG OVERFLOW`. `iap_decode.py`: 0 packets — as expected.
- The next stage is the car: the listen-only build, then the replying build.

## Owner's decision (23.11.2026): AAC — stage 6, at the end
Bluetooth sound first in SBC (it is in BTstack out of the box). AAC is an additional stage after installation in the car, if the SBC quality is not good enough; Details - in the project document, section "Stages".

## Stage D (23.11.2026): probe in the car — the result is in `docs/probe-results.md`
- **Head unit accepts the Pico as an iPod at the USB level:** enumeration, `SET_CONFIGURATION 2` ("iPod USB Interface"), reading the HID report descriptor (96 bytes); In the MODE menu, the source "iPod" instead of "USB".
- **No iAP dialogue:** in ~11 minutes (the listen-only build) not a single SET_REPORT from the head unit. When the iPod is selected, the display shows: "The cable you are currently using is not supported. Please use the Apple iPod/iPhone audio adapter that has been approved by the vehicle manufacturer." — the same as the owner got with an iPhone 13 (Lightning) and an iPhone 17 Pro Max (USB-C).
- No effect: AUX empty / with cable / with live sound; "cold start" (the head unit's USB was not de-energized, the Pico was not restarted).
- The identify build (new target): after connecting, sends General 0x00 RequestIdentify (1 s, then every 3 s, up to 10 times). Head unit collects all reports from endpoint 0x83, but does not respond.
- **Console over UART (GP1, 115200), in all firmwares:** `help`, `status`, `respond on|off`, `poke on|off`, `id`, `send <hex>`, `rep <hex>`, `pid <hex>`, `bcd <hex>`, `serial on|off|<text>`, `str <1..4> <text>`, `reconnect [ms]` (software USB disconnect/reconnect). Checked on the Mac: `serial on` + `reconnect` — macOS sees the serial number. Commands are sent from a terminal tab: `printf 'status\r' > /dev/cu.usbmodem5ACC0548101` (writing to the port from the Claude sandbox is prohibited). Picocom writes the log in parallel.
- Checked later via the console: serial number, PID 1261, HID "HS" (`hid fs|hs`), common ground of AUX with the Pico and sound on AUX — no changes. Gate G1: not passed, but not closed; hypotheses and next steps are in `docs/probe-results.md`.
- Search (agents, 23.11): the main hypothesis is that the head unit needs an iPod on **High Speed** (ipod-gadget successes in cars, including the MINI F56, are on High Speed; the same "silent" picture as with the Acura TLX on Full Speed). The RP2350 cannot do High Speed — options A1–A3 are in `docs/probe-results.md`.
- New console commands (built, not yet flashed to the board): `profile gadget|nano` (an exact copy of the iPod nano 4G on Full Speed: PID 1263, bcdDevice 0001, serial in string 3, configuration 1 — Mass Storage, bcdHID 1.01), `onlyipod on|off` (one "iPod USB Interface" configuration), `bootsel` (reboot into firmware-flash mode without the button — after the first manual flash, firmware can be flashed remotely).
- Notes tied to the logs are in `logs/2026-11-23-car-notes.md` (not in git).

## Stage D3 (23.11.2026): the main hypothesis is that the car is waiting for a Y-cable with a PL2303 bridge
- According to the BMW training documents (ST703, ST1005), the R60 MY11/MY12 manuals and forums: without the Combox unit (up to 09/2010, and Boost CD without it), the car does not talk to an Apple device directly over USB; The stock Y-cable contains a USB→UART bridge **Prolific PL2303**; iAP goes over the serial port to the 30-pin iPod; the sound goes through AUX as an analog signal. Our Yatour CBT300-BMW is also a PL2303 (`067b:2303`), and its message was different ("Insert USB"). Details: `docs/probe-results.md`.
- **New firmware, the PL2303 build**: Pico = PL2303 (067B:2303, bcdUSB 1.10, bcdDevice 0300, the chip vendor's strings), bulk OUT 0x02 / bulk IN 0x83, serial iAP (`FF 55 …`) with General lingo replies; Log: `{` — bytes from the car, `}` — from the probe; `MARK SET_LINE_CODING baud=…`. The `test_serial` tests pass. Not checked on the board.
- The next step (the owner is needed):
  1. On the bench: BOOTSEL → flash the PL2303 build (from `firmware/build/`). The Mac should see `067b:2303` and create `/dev/cu.usbserial-*`. Chain check, from a terminal tab: `stty -f /dev/cu.usbserial-XXXX 19200 raw` and `printf '\xff\x55\x02\x00\x07\xf7' > /dev/cu.usbserial-XXXX`; read the reply with `cat /dev/cu.usbserial-XXXX | xxd`; expected: `ff 55 0e 00 08 'ipod-gadget' 00 a5`.
  2. In the car: Pico in the head unit's USB, picocom log as before; watch the display and run `python3 tools/iap_decode.py logs/<file>.log`.
- All new firmware has the console command `bootsel`: after the first manual flash, further flashing can be done without the button.

## Stage E (23.11.2026, evening): "Y-cable" mode in the car — first iAP dialogue
- The PL2303 build on the head unit's USB: the car accepted the Pico as a PL2303, set the port to **19200 8N1** and sends serial iAP: `FF (30 ms pause) FF 55 0E 00 13 00 00 00 01 00…00 DE` — IdentifyDeviceLingoes (General only, options 0, device_id 0). The probe replies with ACK `FF 55 04 00 02 00 13 E7`, the car takes it, but after ~1,4 s it reconfigures the port and repeats its introduction (cycle ~1,5 s; without ACK, a 1,14 s cycle with no port reconfiguration. Display: in MODE "USB", it cannot be selected, "Insert USB" — as with the Yatour.
- No effect: the DCD/DSR/CTS/RI line signals (`lines 83`, `lines 8b` — the head unit picks them up), a 30 ms reply delay, RequestIdentify and GetDevAuthenticationInfo from the probe, sound on AUX.
- Built, but **not flashed**: commands `ack13 <hex>` (ACK status for 0x13, FF — no ACK) and `extra13 <hex>` (a packet after the reply to 0x13), `delay <ms>`, `lines <hex>`. Next step: Pico into the hub → `bootsel` → flash the PL2303 build → Pico into the head unit → go through the replies in the log (we are looking for which reply makes the head unit send a command other than 0x13). The BOOTSEL button is no longer needed.
- The agent's report on retrofitting a Combox: possible, but non-standard (MOST + K-CAN, coding, a used unit), officially only with Visual Boost/navigation; First, find out the car's options list by VIN.

## Stage F (23.11.2026, night): universal firmware `ipico` — one flash, everything via the console
All targets are now one code base (`firmware/`): `usbmode.c` (two USB "personalities" in one firmware and all TinyUSB callbacks), `ipod_usb.c` + `usb_descriptors.c` (iPod over USB), `pl2303.c` (Y-cable), `rules.c` (reply rules), `bootcfg.c` + `bootcfg_flash.c` (launch script in flash), `console.c`. Targets differ only in their defaults: **`ipico`** — pl2303, responds (main); the listen-only, replying and identify builds were ipod; the PL2303 build was like uni. These four builds were removed from the repository in IPICO-201, `ipico` is the only target. The size of `ipico.uf2` is 114 KB.

Checked without the board (the UART module stayed in the car): all targets build without warnings; tests on the Mac under AddressSanitizer/UBSan — `tests/test_iap.c` and `tests/test_rules.c` (rule parsing and all input errors, prefix matching, order and delay of replies, `once`, `+std`, "silence", queue overflow, rules on top of iAP in the serial and HID-transports, scenario packing, CRC-32, broken/clean flash). **On the board, `ipico` has not been run yet.**

### Console commands (`help` — the same on the board)
| Group | Commands |
|---|---|
| general | `status`, `mode ipod\|pl2303`, `reconnect [ms]`, `bootsel`, `quiet on\|off`, `respond on\|off` |
| iAP | `poke on\|off`, `id` (RequestIdentify), `send <hex lingo cmd …>` (in a 55 LEN … CHK frame), `raw <hex>` (as is; in ipod mode, a raw HID report) |
| rules | `rule <prefix> => <packet> [\| <packet>…] [delay <ms>] [once] [+std]`, `rule list`, `rule del <n>`, `rule clear` |
| descriptors | `pid\|bcd <hex>`, `serial on\|off\|<text>`, `str <n> <text>`; pl2303: `vid\|bcdusb <hex>` |
| ipod | `profile gadget\|nano`, `onlyipod on\|off`, `hid fs\|hs` |
| pl2303 | `lines <hex>` (DCD 01, DSR 02, RI 08, CTS 80), `delay <ms>` (reply delay, default 30), `vreg <wValue> <byte>` / `vreg clear` (replies to vendor register reads) |
| launch | `boot add <command>`, `boot list`, `boot del <n>`, `boot clear`, `boot save` (to flash), `boot load`, `boot erase`, `boot run` |
Descriptors and `mode` apply after `reconnect`. The launch script runs at power-on, before USB starts (the Pico remembers the mode and rules after the ignition is switched off). `boot save` stops interrupts for tens of ms; do not run it in the middle of an exchange.

Rule examples: `rule 00 13 => 00 02 04 13` (ACK with status 04), `rule 00 13 => 00 02 00 13 | 00 14 delay 50` (ACK and GetDevAuthenticationInfo), `rule 00 13 =>` (stay silent).

### Morning scenario (car)
1. **Remind the owner: whether the audio cable is connected to the laptop** (and how many rings the AUX plug has: TRS — 3, TRRS — 4; The hypothesis about control via the mini-jack can only be checked physically).
2. Log: `picocom -b 115200 -g logs/<date>-car-uni.log /dev/cu.usbmodem5ACC0548101`.
3. Flash once: the Pico (it now runs the 18:50 build with `bootsel`) → into the hub → `printf 'bootsel\r' > /dev/cu.usbmodem5ACC0548101` → copy `firmware/build/ipico.uf2` to `RP2350` → in the log `==== iPico …` → `status`. Pico → into the head unit.
4. Make sure the car sends `IdentifyDeviceLingoes` again (as in the evening).
5. Automatic sweep without the owner: from a terminal tab `python3 tools/probe_sweep.py /dev/cu.usbmodem5ACC0548101 logs/<date>-car-uni.log 5` — ACK statuses (02, 04, 05, 06, 07, 10, 11), silence, ACK + 0x14, ACK + RequestIdentify, delays 5/150/500 ms, lines, `vreg`. It stops at the first variant, after which the head unit sends a new command, and prints it.
6. The variant found is `boot add …` + `boot save`; we then analyze the next head unit command the same way (rules, without reflashing).
- 24.11: the owner's AUX cable plug is TRS (3 contacts). How many contacts the AUX socket in the car has (near the gear lever) cannot be seen without disassembling the console.


## Stage G (24.11.2026): gate G1 passed — the car sees the iPod, shows names, the buttons work
- Details: `docs/probe-results.md`, section "Gate G1 passed". Code: `firmware/ext.c` (General exchange for MINI + Extended Interface, modeled on espod), console `mini on|off`, `meta …`; bridge `tools/music_bridge.py` (Music on the Mac ↔ Pico: metadata, next/prev/play/pause, transliteration).
- Launch scenario in flash Pico: `quiet on`, `mode pl2303`, and `lines 01`.
- Not flashed: the track selection fix (`b0591f6`) is held by the owner's decision, because the scheme with the Mac is temporary.
- Next stage: Bluetooth (A2DP sink + AVRCP) in the Pico 2 W and the PCM5102 DAC → AUX. **The DAC must be ordered.**

## Stage H (24–25.11.2026): Bluetooth LE (AMS) — the phone without control wires, sound by wire
- `firmware/bt.c` + `ams.c`: Pico is a BLE accessory "MINI iPod" (the ANCS request is in the advertisement; the name and AMS are in the scan response); LE only, without HFP/A2DP). Just Works pairing with bonding; AMS: title/artist/album/duration/position/state → car; Buttons of the car → iPhone (next, prev, toggle). Checked in the car with Spotify: the name on the display, "forward" works, "back" is a restriction of free Spotify, pause is pressing the volume knob (PlayControl 01 → AMS toggle).
- The launch script is moved to the 4th sector from the end (the last one is lost when a UF2 is flashed; the Bluetooth keys are in front of it).
- **The failure "iPod did not appear after the night" (25.11) was analyzed from the log:** after the introduction, the car reads the names of ALL tracks one by one (`04:0020` in a row, ~33 ms per track), while the Pico reported 3000 tracks (as espod does) → "loading" for about 2 minutes, and the iPod did not appear in the menu. With `meta track 0 10` (10 tracks), iPod appears immediately. Recorded in the launch script: `quiet on`, `lines 01`, and `meta track 0 10`.
- Still open in the firmware: with 10 tracks, the "next" number after 9 is 0 (wraps around); `bt_on_ctrl` should count 9→0 as "forward" and 0→9 as "back". Flash with the Pico connected directly to the Mac (the hub is unreliable).
- **25.11, in the afternoon — ignition tests:** (1) turned off and on at once: Pico froze after a USB power failure (the log stops after `USB SUSPEND`) → added a watchdog timer 3 s; (2) with the key removed it worked. Autoplay Play: it triggered when the car was opened (the phone was playing in a pocket), t. k. the head unit switches to iPod mode (EnterRemoteUIMode) at EVERY start after ~5 s, even when the source is the radio. **Autoplay is off and removed from the launch script** (`quiet on`, `lines 01`, `meta track 0 10`): the head unit starts the music itself when the source is the iPod (PlayControl 01 about 10 s after power-on).
- Final test after the night/alarm with the new firmware: Pico 0,85 s, "cable" 2,1 s, AMS 3,0 s, iPod mode 5,4 s, the head unit itself started playback — **source iPod, music plays**.
- Firmware without a UART module: "touch at 1200 baud" on the Pico's own port (`stty -f /dev/cu.usbserial-XXXX 1200`) → BOOTSEL mode.
- Risk to note: the head unit starts playback with the "switch" command (01); If the phone is already playing, the head unit may pause it. If this happens, turn the first 01 after the start into Play.
- 25.11, a repeat after the USB was de-energized (about 3 min after the alarm): the car was opened — Pico 0,85 s, phone over BLE 2,2 s, iPod mode 5,4 s (still before the ignition), no music; Started with the iPod source, and the music played together with the head unit. **Stage H passed.**

## Stage O (02–03.12.2026): sound over Bluetooth (A2DP) → Pico Audio Pack; log and console over Bluetooth
- **What is in `ipico`:** A2DP sink (SBC, without HFP/HSP) → BTstack decoder → PCM ring (8192 frames, `audio_ring.c`) → DMA → PIO I2S (`i2s_out.pio`, DATA GP9, BCK GP10, LRCK GP11) → Pico Audio Pack. The Bluetooth name is always MINI iPod. The log and the console go over BLE (Nordic UART service): `tools/blelog.py` (`--once N commands…` runs a one-time session, `--name`); `bootsel` over Bluetooth starts the bootloader without a button, then `cp build/ipico.uf2 /Volumes/RP2350/`.
- **Auto-connection:** when the iPhone is switched on, it connects over LE by itself (AMS, ~1,5–3 s, key stored), and the Pico itself connects the sound (`a2dp_task`: attempts every 10 s to the stored phone). After "Forget This Device", pair it again once; the iPhone sometimes shows two "MINI iPod" entries (LE and Classic) for a while, then one.
- **Head unit simulation over USB:** `tools/radio_play.py /dev/cu.usbserial-… [toggle|play|pause|next|prev]` sends EnterRemoteUIMode and PlayControl (as the car does) in pl2303 mode. The phone receives the command over AMS. On the bench, play over AMS sometimes does not start a stopped Spotify (the queue has ended); in that case, press play on the phone by hand.
- **Main findings:** (1) the silence was caused by the Pico board being rotated by 180° on the Pack (the connector is symmetrical, with no key); USB of the Pico and the inscription "i2s headphone line" on one end); (2) the crackle was not caused by the CPU (SBC decoder load 12 %, main loop without pauses > 20 ms), but by lost A2DP packets and pauses of up to 130 ms on the air: the BLE log and the short LE connection interval took up the air time; remedy: request a 150 ms connection interval from the phone and the Mac (`LE_INTERVAL_*` in `bt.c`) and advertise once per 1 s while the phone is connected; (3) dropping frames is replaced by smooth adjustment of the output frequency (PIO divider ±0,5 %, `audio_ring_servo`).
- **Metrics (`STAT` lines every 10 s, `tools/stat_summary.py <file>`):** packet losses by RTP numbers, intervals, decoder time, loop pause, ring level, underruns, sample jumps; cumulative from the start of the stream — `STAT total…`. Acceptance 03.12: 0 underruns and overflows over ≈ 650 s of sound, packet losses 0, gap between packets ≤ 48 ms, decoder load 12,4 %. Before the fix (with log): 32 lost packets in 10 s, pause up to 134 ms, underrun once every ~5 s.
- **Diagnostics (kept in the firmware):** `audio`, `vol`, `tone <Hz>`, `pat <hex>`, `pins`, `scan`, `p22`, `amp 0|1|z`. Attention: on the RP2350, an input with a pull-down sticks at 1 (error E9), so `scan`/`p22` does not prove that the board is connected.
- **Open:** (a) audit of the audio path (sub-agent): clicks at the stream boundaries (no fades at start/pause/underrun); when the frequency changes between 44,1 ↔ 48 kHz the ring is not cleared; volume rounding below 100 % without dithering — a small iteration; (b) AAC: BTstack gives only negotiation, there is no decoder; candidate Helix AAC (RPSL, integer-only, "raw" blocks, strip LATM ourselves), commercial path: a request to the codec licensor (CDK); the load must be evaluated by measurement (SBC now 12 %); (c) autoplay of music in the car is turned off (stage H decision), and Play comes from the head unit.
