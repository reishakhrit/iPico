# iPico 1.3

Release 1.3 reorganizes the code of the firmware; the behaviour does not change. The features are those of [release 1.0](https://github.com/reishakhrit/iPico/releases/tag/v1.0).

## What is in this release

- `ipico-1.3.uf2`: the firmware for the Raspberry Pi Pico 2 W (the `ipico.uf2` build of the tag `v1.3`, renamed).
- `README.md`: how to put the firmware on the board and connect it. Start here.
- `LICENSE` and `THIRD_PARTY_NOTICES.md`: the license of the project and the licenses of the components inside the firmware.

SHA-256: see `ipico-1.3.uf2.sha256` attached to the release.

## Changes since 1.2

- Five large files are split into modules, each in its own directory. The behaviour does not change:
  - `firmware/a2dp.c` into `firmware/a2dp/` (`a2dp.c`, `a2dp_avrcp.c`, `a2dp_codec.c`, `a2dp_media.c`, `a2dp_trace.c`) (IPICO-230).
  - `firmware/iap.c` into `firmware/iap/` (`iap.c`, `iap_general.c`, `iap_packet.c`, `iap_send.c`) (IPICO-231).
  - `firmware/console.c` into `firmware/console/` (`console.c`, `console_boot.c`, `console_cmds.c`, `console_info.c`) (IPICO-232).
  - `firmware/ext.c` into `firmware/ext/` (`ext.c`, `ext_remote.c`, `ext_reply.c`, `ext_send.c`) (IPICO-233).
  - `firmware/pl2303.c` into `firmware/pl2303/` (`pl2303.c`, `pl2303_desc.c`, `pl2303_usb.c`, `pl2303_vendor.c`) (IPICO-234).
- The firmware reports version 1.3 (IPICO-240).

# iPico 1.2

Release 1.2 reorganizes the Bluetooth code of the firmware; the behaviour does not change. The features are those of [release 1.0](https://github.com/reishakhrit/iPico/releases/tag/v1.0).

## What is in this release

- `ipico-1.2.uf2`: the firmware for the Raspberry Pi Pico 2 W (the `ipico.uf2` build of the tag `v1.2`, renamed).
- `README.md`: how to put the firmware on the board and connect it. Start here.
- `LICENSE` and `THIRD_PARTY_NOTICES.md`: the license of the project and the licenses of the components inside the firmware.

SHA-256: see `ipico-1.2.uf2.sha256` attached to the release.

## Changes since 1.1

- The Bluetooth code `firmware/bt.c` is split into modules in `firmware/bt/` (`bt.c`, `bt_link.c`, `bt_ams.c`, `bt_order.c`, `bt_vr.c`, `bt_nus.c`). The behaviour does not change (IPICO-215).
- The firmware reports version 1.2 (IPICO-223).

# iPico 1.1

Release 1.1 fixes findings of the code audit of 17.12.2026 and removes a console command. The features are those of [release 1.0](https://github.com/reishakhrit/iPico/releases/tag/v1.0).

## What is in this release

- `ipico-1.1.uf2`: the firmware for the Raspberry Pi Pico 2 W (the `ipico.uf2` build of the tag `v1.1`, renamed).
- `README.md`: how to put the firmware on the board and connect it. Start here.
- `LICENSE` and `THIRD_PARTY_NOTICES.md`: the license of the project and the licenses of the components inside the firmware.

SHA-256: see `ipico-1.1.uf2.sha256` attached to the release.

## Changes since 1.0

- A track number from the radio that is outside the track list is ignored; it no longer causes Next or Previous commands to the phone (IPICO-206).
- The `bootsel` console command is removed. Flashing uses the BOOTSEL button. The reboot into BOOTSEL at 1200 baud over USB is kept (IPICO-211).
- iAP: a serial frame that is too long to send is logged. Acknowledgements owed when the radio leaves Extended mode are completed silently and are no longer sent (IPICO-210).
- Crash log: a hang without a hardware fault in the first 20 seconds is compared with the previous record by its last program counter and LR samples. When the two newest records are early ones without a fault, no further early record without a fault is written. The report has a line with the last LR samples (IPICO-207).
- Recorder: the line about damaged recorder data prints the value that was read (IPICO-208).
- The audio jumps counter is removed from the STAT line (IPICO-209).
- The firmware reports version 1.1 (IPICO-213).

# iPico 1.0

iPico is a small do-it-yourself box that lets the stock MINI Boost CD radio of a MINI Countryman R60 play music from an iPhone over Bluetooth, with track names on the radio display and steering wheel buttons. The firmware runs on a Raspberry Pi Pico 2 W with an audio board.

## What is in this release

- `ipico-1.0.uf2`: the firmware for the Raspberry Pi Pico 2 W (the `ipico.uf2` build of the tag `v1.0`, renamed).
- `README.md`: how to put the firmware on the board and connect it. Start here.
- `LICENSE` and `THIRD_PARTY_NOTICES.md`: the license of the project and the licenses of the components inside the firmware.

SHA-256: see `ipico-1.0.uf2.sha256` attached to the release.

## What it does

Track names, the steering wheel buttons and the sound were checked in one car with one radio and one iPhone. The volume adjustment is covered by tests on a computer; its check in the car is not recorded yet.

- Pairing: the iPhone asks for a six-digit code; in this build it is 012345. Without the code, the phone cannot pair.
- Shows the artist, album and track names of the iPhone on the radio display.
- Next, previous and play/pause work from the steering wheel and from the radio.
- Plays the iPhone sound over Bluetooth (A2DP) through the AUX input of the radio.
- After the first phone connection since the box started, it steps the iPhone volume towards about 90 % (once per start of the box).

## Tested with

One MINI Boost CD radio (BMW part number 6512 3456762-01, a unit that came from North America) in a MINI Countryman R60 (2012) with one iPhone. Other radios of the same family should work the same way; this was not tested. Other audio boards than the Pimoroni Pico Audio Pack were not tested; the hardware page lists what a suitable board needs.

## Limits

- Works with an iPhone only: the track names and buttons use a service that only iPhones provide.
- No phone calls: the box only receives music.
- Sound is AAC (the iPhone's profile, up to 256 kbit/s) with SBC as the fallback.
- The box does not start playback by itself: music starts with the radio's Play button.
- Seek (fast forward and rewind) is not implemented in 1.0; the seek commands from the radio are dropped and nothing is sent to the phone.
- This is a hobby project, not a product, and it is not affiliated with Apple or BMW/MINI.

## Source

The source code is in this repository. The build instructions are in `firmware/README.md`.
