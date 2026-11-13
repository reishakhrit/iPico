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
- **Git**: local repository; personal data in `private/` (in `.gitignore`).

Build:
```bash
source env.sh
cmake -S firmware/hello -B firmware/hello/build
make -C firmware/hello/build
```

Still to check on the hardware: flash `hello.uf2` (BOOTSEL → copy the file), check the CH343 logic at 3,3 V, see the lines in the terminal at 115200.

Next stage: plan the probe firmware (Plan Mode).
