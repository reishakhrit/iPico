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
