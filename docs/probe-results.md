# Probe in the car: results (trip of 23.11.2026)

Historical document of 11-24.11.2026. The present device is described in the [README](../README.md) and [hardware/README.md](../hardware/README.md).

Car: MINI Countryman R60 (2012), the stock head unit ("Boost"), the head unit's USB socket. Probe: Raspberry Pi Pico 2 W (RP2350, USB Full Speed only), firmware `firmware/` (VID 05AC, PID 1297 "iPhone 4", configuration 2 "iPod USB Interface" = UAC1 + HID iAP, modeled on [ipod-gadget](https://github.com/oandrew/ipod-gadget)). Log: UART0 → CH343 → Mac (picocom), the Mac on battery power. Logs and notes are in `logs/2026-11-23-car-*` (not in git).

## What the head unit does over USB (the same in all runs)

Sequence of requests on connection (`logs/2026-11-23-car-silent.log`):

| № | Request. | Meaning. |
|---|---|---|
| 1 | `00 05` | Set Address |
| 2–3 | `80 06 0100` (8, then 18 bytes) | device descriptor |
| 4–5 | `80 06 0200` (9, then 18 bytes) | configuration 1 ("PTP", 18 bytes in full) |
| 6–7 | `80 06 0300` (2, then 4 bytes) | language list |
| 8–9 | `80 06 0302` (2, then 10 bytes) | string 2 "iPod" |
| 10–11 | `80 06 0201` (9, then 149 bytes) | configuration 2 in full |
| 12–15 | strings 1 "Apple Inc." and 2 "iPod" again | |
| 16–17 | configuration 2 again | |
| 18 | `80 00` | Get Status of the device |
| 19 | `00 09 0002` | **SET_CONFIGURATION 2** |
| 20 | `81 06 2200` interface 2 | HID report descriptor (96 bytes; with `hid hs` — 208 bytes, the head unit takes the length from the HID descriptor) |

- On the first insertion the whole cycle repeats twice (bus reset after ~0,3 s); after that the device stays configured. On repeated insertions there is one cycle.
- After that, **nothing**: no SET_IDLE, no GET_REPORT, no SET_INTERFACE for audio, no Apple vendor requests (0x40, etc.), not a single SET_REPORT (iAP packets).
- Head unit polls the 0x83 interrupt endpoint: everything the probe puts there (RequestIdentify) is taken.
- Does not read strings 3/4 (configuration names). Reads the serial number (string 5) if there is one.
- In the MODE menu, the source **"iPod"** appears instead of "USB". On the first insertion, the head unit switched from AUX to the tuner; later, on insertion, it switched straight to the iPod (probably it remembers the last source; not checked).
- `tools/iap_decode.py` on all five logs: packets from the radio: 0; authentication requests: none.

Display when selecting the source iPod (three screens in a row):
«The cable you are currently using is not supported.» / «Please use the Apple iPod/iPhone audio adapter» / «that has been approved by the vehicle manufacturer.»
("The cable you are currently using is not supported. Please use an Apple audio adapter for iPod/iPhone approved by the car manufacturer.")
The owner previously received this same message with real iPhone 13 (Lightning) and iPhone 17 Pro Max (USB-C) devices.

## Experiments

| # | What was changed | Log. | Display. |
|---|---|---|---|
| 1 | the listen-only build, listen only, ~11 min | configuration 2, packets 0 | unsupported |
| 2 | AUX: cable inserted / removed / live sound from the iPhone via a third-party adapter | unchanged | unsupported |
| 3 | "Cold start" (ignition off/on) | The Pico was not restarted and there was no bus reset: the head unit's USB was not de-energized, so the experiment was not a real cold start. | unsupported |
| 4 | the identify build: the probe itself sends General 0x00 RequestIdentify (10 times) | the head unit takes all reports and does not respond | unsupported |
| 5 | Serial number (40 hex characters) | the head unit reads string 5, packets 0 | unsupported |
| 6 | PID 1261 (iPod Classic) + serial number | packets 0 | unsupported |
| 7 | HID report descriptor "HS" (208 bytes) + serial number | the head unit reads 208 bytes, packets 0 | unsupported |
| 8 | All at once (HS + serial + 1261 + RequestIdentify) | RequestIdentify takes the report (report 02) and does not respond | unsupported |
| 9 | AUX → Mac headphone jack (shared ground with Pico), then the sound from the Mac (in AUX mode, the sound is heard) | packets 0 | unsupported |

Experiments 5–9 were done without reflashing, with console commands (`serial`, `pid`, `hid`, `poke`, `reconnect`).

## Not tested
- **High Speed.** Real 30-pin iPod/iPhone runs on High Speed; RP2350 can only use Full Speed. ipod-gadget also uses Full Speed, and the author got it working in his car (the brand is not named).
- **What is inside the stock BMW/MINI Y-cable** and what exactly does the head unit check in it?
- **A truly cold start** (with the head unit's USB de-energized).
- An exact copy of all descriptors of the real device (including iPhone configurations 3/4, endpoints of the PTP interface).

## Conclusion on gate G1
**Not passed, but not closed.** The head unit accepts the probe as an iPod at the USB level and does not reject it before the source is selected, but it never starts an iAP dialogue, and when the source is selected it replies "cable not supported". The decision is made before iAP and does not depend on any of the tested parameters.

## Hypotheses and what to do (search for 23.11.2026)

The search was conducted by agents: issues ipod-gadget/ipod, documents BMW/MINI, dumps of real devices, forums. No teardowns of the stock Y-cable and no captures of the exchange with the MINI R60 head unit were found. Labels: **[fact]** — primary source (code, log, document), **[retelling]** — forums, **[conclusion]** — our conclusion.

### 1. The head unit expects a Y-cable with a USB→UART bridge (PL2303), not an iPod: the main hypothesis
- [fact] BMW training document ST703 "USB/Audio Interface" (SA 6FL, 2007): the USB host is the SBX High unit (USB 1.1, 12 Mbit/s); the iPod requires an adapter cable; "USB is used to control the iPod, the socket is used for sound"; The socket schematic has only USB_VCC, D−, D+, GND and AUX L/R/GND; there are no identification lines. [PDF](https://ia600902.us.archive.org/26/items/BMWTechnicalTrainingDocuments/ST703%20March%202007%20Updates/02_USB-Audio%2520Interface.pdf)
- [fact] BMW training document ST1005 "Combox": from 09/2010, the ULF-SBX High/TCU units are replaced by the Combox; Only with Combox does the iPhone work on an ordinary Apple cable, and the sound goes over USB; "incompatible iPods are still connected with a Y-cable." [PDF](https://archive.org/download/BMWTechnicalTrainingDocuments/ST1005%20Combox/Combox_web.pdf)
- [fact] R60 MY11 and MY12 manuals (Radio MINI Boost CD): for sound, the iPod is connected to USB **and** to the audio socket; The option "or a conventional cable" appears only in MY13 for cars with Combox. [MY12](https://minipub-prod.bmwgroup.com/content/dam/mini/PDF/archiveownermanuals/MY12/01402914828_r60_basis_0712_ue__2012.pdf)
- [retelling, plausible] Inside the standard Y-cable is a bridge **Prolific PL-2303**; the head unit sees a serial port and talks to the iPod over serial iAP via the 30-pin connector, and the sound goes through AUX as an analog signal. [1addicts, 2013](https://1addicts.com/forums/showthread.php?t=759885)
- [fact, ours] The Yatour CBT300-**BMW** is exactly a PL2303 `067b:2303` (USB 1.1, bcdDevice 0x0300), and with it the head unit wrote not "cable not supported" but "Insert USB" — so it accepted the "cable" (`docs/yatour-cbt300.md`).
- [conclusion] The head unit does not serve an Apple device connected directly over USB at all — hence "cable not supported" without a single iAP packet, the same for the probe and for real iPhone 13/17. **Pico must present itself as a PL2303 bridge and talk like an iPod over serial iAP.** Full Speed is suitable for this (PL2303 has the same speed).
- Done: the PL2303 firmware build (see below; removed from the repository in IPICO-201, the PL2303 mode is in `ipico`). Unknown: the exact VID/PID/strings of the stock cable (we take them from Yatour), the port speed, and who starts the conversation; the log will show it.

### 2. USB High Speed (for direct Apple device connection; for our car probably not important)
- [fact] ipod-gadget worked on High Speed from 2017 until March 2025 (`731a471`: `.max_speed = USB_SPEED_HIGH`); commit `fda808e` (18.03.2025) — "support USB_SPEED_FULL only"
- [fact] MINI Cooper F56 (2015) with Pi Zero 2 W worked after switching back to High Speed (fork alexankitty/ipod-gadget): [issue #36](https://github.com/oandrew/ipod-gadget/issues/36).
- [fact] Acura TLX, already on Full Speed: enumeration, reading the HID report descriptor, then silence and "unsupported" — the same picture as ours: [issue #33](https://github.com/oandrew/ipod-gadget/issues/33). Similar "quiet" cases: Volvo [#24](https://github.com/oandrew/ipod-gadget/issues/24), [ipod#2](https://github.com/oandrew/ipod/issues/2).
- [fact] The author of ipod-gadget: some docks seem to ignore the HID descriptor they receive and use their own, based on the connection speed ([#28](https://github.com/oandrew/ipod-gadget/issues/28)).
- [fact] All dumps of real 30-pin iPhone/iPod devices are High Speed (they have a Device Qualifier). A bad cable drops the iPod to Full Speed, and the head unit's message is about the "cable". [conclusion] The head unit probably rejects "iPod on Full Speed" before iAP.
- [fact] Head units always start iAP themselves (BMW ComBox — StartIDPS, others — IdentifyDeviceLingoes): [#23](https://github.com/oandrew/ipod-gadget/issues/23). Since no SET_REPORT has come at all, the failure is at the USB level.
- The RP2350 cannot do High Speed. If hypothesis 1 is not confirmed, the check is ipod-gadget on a board with a High Speed USB-device (see "Options").

### 3. Differences between descriptors and real devices (console-checked, weak evidence)
- [fact] All real 30-pin devices have bcdDevice **0x0001** (ours is 0x0310, taken from ipod-gadget); the serial number is always present, string 3 (40 hex for iPhone, 16 hex for nano/classic).
- [fact] iPod nano 4G on Full Speed ([lsusb](https://pastebin.com/Frr3hjgr)): PID 1263, 2 configurations, configuration 1 — Mass Storage 08/06/50 with two bulk endpoints and no string, configuration 2 — string 4, **bcdHID 1.01**, HID descriptor 96 bytes. Our configuration 1 is "PTP" without endpoints: no real device has this.
- [retelling] BMW training document on SA 6FL: with an ordinary Apple cable the iPod is switched on as a USB drive (MSC); with an adapter, USB is for control and the sound goes through the socket.
- Prepared in the firmware: `profile nano` (exact copy of the nano 4G FS), `onlyipod on` (one "iPod USB Interface" configuration), `bcd 0001`. Check in the car: 5 minutes.

### 4. Sound and coding (secondary)
- [retelling] Coding parameter `USB1_IPOD_AUDIO` = ANALOG/DIGITAL/BOTH in the media module: on R56/R60 with MINI Connected, switching to DIGITAL allowed playback from an ordinary Lightning cable. Whether Boost CD has one without MINI Connected is unknown.
- [retelling] An Apple Lightning→30-pin adapter plus a Y-cable worked for owners: so the decision is not based on a simple PID list.
- [retelling] There are two versions of the standard MINI Y-cable (with and without Visual Boost); replacing the version fixed "not supported" on iPhone 4. What differs between them is unknown.
- AUX (plug, sound, common ground) did not affect us — see the experiments.

## The PL2303 firmware build (Y-cable mode)
- USB: VID 067B, PID 2303, bcdUSB 1.10, bcdDevice 0x0300, strings "a chip vendor" / "USB-Serial Controller", one configuration, vendor interface 0xFF: interrupt IN 0x81 (10 bytes), bulk OUT 0x02 and bulk IN 0x83 (64 bytes).
- Vendor queries PL2303 (0x40/0xC0) are received and written in the log (reading zeros); SET/GET_LINE_CODING, SET_CONTROL_LINE_STATE,BREAK – received, the speed is written to the log (`MARK SET_LINE_CODING baud=…`).
- Bytes from the head unit → log `{ …` → parsing of serial iAP (`FF 55 LEN …`, the stream is split automatically) → General lingo replies, as in the ipod program → log `} …`. Log parsing - `tools/iap_decode.py` (understands `{`/`}`).
- The console is the same: `status`, `respond`, `poke` (RequestIdentify over the serial port), `send <hex>`, `rep <hex>` (raw bytes), `pid`/`bcd`/`str`/`serial`, `reconnect`, `bootsel`.
- Verified: build without warnings; `test_serial` tests (cut-off stream, garbage, bad checksum, ReturniPodName response `FF 55 0E 00 08 …`). Not yet checked on the board or in the car.

## Options Further (Owner Decides)
| Option | What it gives | Cost / risk |
|---|---|---|
| **0. The PL2303 build on Pico** (hypothesis 1) | A direct check of the main hypothesis; nothing needs to be bought. | One manual firmware flash (BOOTSEL), check on the Mac, then in the car |
| **A1. The owner's Raspberry Pi 4** as a High Speed probe: ipod-gadget (High Speed) via USB-C in device mode | Direct check of hypothesis 1, no purchase needed | Contradicts the "Pico only" decision; powering the Pi 4 only from the head unit's USB (500 mA) is unreliable — it needs separate power and a cable without a VBUS line; It can be checked on the bench with a Mac. |
| **A2. Pi Zero 2 W** with ipod-gadget (High Speed) | Path confirmed on the MINI F56; powered from the head unit's USB | not in stock at a retailer |
| **A3. Microcontroller with High Speed USB** (Teensy 4.x, STM32 with HS PHY, ESP32-P4) | Final platform if A1/A2 confirms speed | Transfer firmware; purchase |
| **B. More experiments on Pico** (`profile nano`, `onlyipod`,`bcd 0001`) | Cheap check of hypothesis 2 | 5 minutes in the car; evidence weak |
| **C. Fallback option for the project**: Tune2Air WMA1000 / Lightning-to-30-pin adapter + Y-cable | Ready-made solutions | The original Y-cable is not available |


## Gate G1 is passed (24.11.2026)
The key to the solution was found by agents in the working project [martinroger/ipodesp32](https://github.com/martinroger/ipodesp32) / [espod](https://github.com/martinroger/espod) (MIT); MINI with Radio Boost CD, PL2303 bridge, 19200 baud):
1. **The head unit expects not an iPod over USB, but a Y-cable with a PL2303 bridge** (`067B:2303`); iAP runs over the serial port.
2. **The DCD line of the bridge is active** (in the cable the iPod pulls it to ground); ours is `lines 01`.
3. **After the ACK to IdentifyDeviceLingoes, the iPod itself requests GetAccessoryInfo (0x27)** for types 00, 01, 04, 05, 06, 07 — in a chain, by the 0x28 replies. Without it, the head unit repeats its introduction endlessly.

Next, the car itself: protocol versions (General, 03, 04), model (we reply as iPod 5.5G "PA146FD"), software version, RequestExtendedInterfaceMode/EnterExtendedInterfaceMode, then Extended Interface (lingo 0x04): status, database (0x16/0x17/0x18/0x1A), shuffle/repeat, track selection (0x28/0x37), names (0x20/0x22/0x24/0x0C), PlayControl.

Result in the car (firmware `ipico` + the bridge `tools/music_bridge.py` with Music on the Mac, sound from the Mac into AUX): **iPod** appears in MODE, the display shows the **name of the current song**, the list scrolls, **next/prev from the car switch songs in Music**. Found defects (track number when selecting from a list, "Loading" after the selection) are fixed in firmware `b0591f6`; not yet flashed to the board.

Next stage — replacing the Mac with the phone: Bluetooth A2DP + AVRCP in the Pico 2 W, sound through the PCM5102 DAC to AUX (the DAC module must be ordered).
