# iPico: iPhone music with track names for the MINI Countryman R60 (MINI Boost CD radio)

![The radio display of a MINI Countryman R60 in iPod mode, fed by the box](docs/images/readme-dashboard.jpg)

*The radio display in iPod mode. The title line shows "Spotify", the title the Spotify app sends during an advertisement, not a track name.*

iPico is a do-it-yourself box for the MINI Countryman R60 (2012) with the MINI Boost CD radio. It plays your iPhone's music over Bluetooth through the AUX input of the car, shows the track names on the radio display, and works with the steering wheel buttons. The box is built from a Raspberry Pi Pico 2 W and a small audio board, connected with two cables.

As far as the author knows, no ready-made device does this. The adapters the author tried either only supplied power or were plain receivers, so the author built one. The project is open, so that other owners of the same car can build it, check it and improve it.

This project is not affiliated with Apple or BMW/MINI. Product names are used only to describe compatibility. "iPod mode" is the name of a radio feature.

## What you need

- A Raspberry Pi Pico 2 W.
- A Pimoroni Pico Audio Pack (PIM544), or another audio board as described in [hardware/README.md](hardware/README.md).
- Two cables: a USB cable with data lines (to the car's USB socket) and a 3.5 mm AUX cable (to the car's AUX input).
- A printed case is optional. See [hardware/README.md](hardware/README.md).

## Three steps

1. **Get the firmware.** Download the file `ipico-1.0.uf2` from the Releases page of this repository. The link will be added when version 1.0 is published.
2. **Put it on the board.** Hold the BOOTSEL button on the Pico, plug it into your computer, release the button, and copy the file onto the drive that appears. The board restarts by itself. Step-by-step instructions are in [release/README.md](release/README.md).
3. **Connect it.** Plug the USB cable into the car's USB socket and the AUX cable into the AUX input. Turn on the radio, switch it to iPod mode, and start the music on your iPhone.

## Project history

- **November 2026:** the first tests with a board that imitates an iPod for the radio.
- **Late November 2026:** the radio accepted the box and showed the name of the current song; the next and previous buttons worked.
- **Early December 2026:** the sound started to play through the box over Bluetooth, and AAC audio was added.
- **December 2026:** log levels, a volume adjustment, and the first release candidate (1.0-rc1).

The full history is in [docs/HISTORY.md](docs/HISTORY.md).

## Limits

- Works with an iPhone only.
- Phone calls stay on the phone. The box plays music only.
- Tested with one MINI Countryman R60 (2012) and one iPhone. The radio is a MINI Boost CD (BMW part number 6512 3456762-01), a unit that came from North America; whether the part number of the European unit is different is not known. Other radios of the same family should work the same way; this was not tested.

## Read more

- [release/README.md](release/README.md): how to install the firmware, for people who have never built anything.
- [hardware/README.md](hardware/README.md): the parts, the wiring, the case, and how to choose another audio board.
- [firmware/probe/README.md](firmware/probe/README.md): how to build the firmware from the source code.
- [firmware/probe/VOLUME.md](firmware/probe/VOLUME.md): how the box adjusts the phone volume.
- [firmware/probe/LOGGING.md](firmware/probe/LOGGING.md): the log levels and how to send a useful log.
- [tools/README.md](tools/README.md): the helper scripts and the tests.
- [docs/HISTORY.md](docs/HISTORY.md): the full project history.

## License

The code and documents written for this project are released under the MIT License. See [LICENSE](LICENSE). The firmware also contains third-party code under other licenses, including the Raspberry Pi Pico SDK, the Bluetooth stack and the FFmpeg audio decoder. They are listed, with their license texts, in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
