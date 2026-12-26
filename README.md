# iPico: iPhone music with track names for the MINI Countryman R60 (MINI Boost CD radio)

![The radio display of a MINI Countryman R60 in iPod mode, fed by the box](docs/images/readme-dashboard.jpg)

*The radio display in iPod mode. The title line shows "Spotify", the title the Spotify app sends during an advertisement, not a track name.*

iPico is a do-it-yourself box for the MINI Countryman R60 (2012) with the MINI Boost CD radio. It plays your iPhone's music over Bluetooth through the AUX input of the car, shows the track names on the radio display, and works with the steering wheel buttons. The box is built from a Raspberry Pi Pico 2 W and a small audio board, connected with two cables.

This guide is for a person who has never built anything. It goes from the shopping list to the first song in the car.

## Why this project exists

As far as the author knows, no ready-made device does this. The adapters the author tried either only supplied power or were plain receivers, so the author built one. The project is open, so that other owners of the same car can build it, check it and improve it.

This project is not affiliated with Apple or BMW/MINI. Product names are used only to describe compatibility. "iPod mode" is the name of a radio feature.

## Limits first

- Works with an iPhone only.
- Phone calls stay on the phone. The box plays music only.
- Seek (fast forward and rewind) is not implemented yet; the seek commands from the radio are dropped and nothing is sent to the phone.
- The box does not start the music by itself. Press Play on the radio.
- Tested with one MINI Countryman R60 (2012) and one iPhone. The radio is a MINI Boost CD (BMW part number 6512 3456762-01), a unit that came from North America. Whether the part number of the European unit is different is not known. Other radios of the same family should work the same way; this was not tested.

## 1. What to buy

| Part | What to buy | Why |
| --- | --- | --- |
| Raspberry Pi Pico 2 W | The **Pico 2 W with the pin headers already soldered on**. If a shop sells it with loose headers, ask for the soldered version, or solder the headers yourself before you start. | The audio board sits on the pins, so no soldering of the audio board is needed. |
| Pimoroni Pico Audio Pack (PIM544) | The Pack from Pimoroni (product code PIM544). | It is the audio board that was tested. It sits on the Pico's pins and gives a 3.5 mm stereo output. |
| USB cable, A to micro-B, **with data lines** | A cable that carries data, not only power. | It connects the box to the car's USB socket. Many cheap charging cables carry power only and will not work. |
| 3.5 mm AUX cable | A stereo cable with a 3.5 mm plug at both ends. | It connects the Pack's output to the car's AUX input. |
| 3D-printed case (optional) | See section 4. | It protects the boards. |

The Pimoroni Pico Audio Pack is the recommended audio board. Another board works only if it matches section 5; see section 5 before you buy one.

## 2. The firmware

Download the file `ipico-X.Y.uf2` (X.Y is the version number in its name) from the [latest release](https://github.com/reishakhrit/iPico/releases/latest) on the Releases page of this repository. You do not need to build the firmware; the build is described in [firmware/README.md](firmware/README.md) for people who want to change the code.

## 3. Assemble the box

1. Push the Pico 2 W onto the pins of the Pimoroni Pack.
2. Check the orientation before you power it. The connector has no key, and a board turned by 180 degrees gives no sound. The USB port of the Pico and the printed text "i2s headphone line" of the Pack are on the same end. See [hardware/README.md](hardware/README.md).
3. Connect the 3.5 mm AUX cable to the jack of the Pack.

The wiring and the pin list are in [hardware/README.md](hardware/README.md).

## 4. The case (optional)

The repository has the files of a case for the Pico 2 W with the Pimoroni Pack:

- `hardware/enclosures/printable/case_lower.stl` and `case_upper.stl` (the 3D models), and `hardware/enclosures/printable/case.png` (a picture of the assembled case).

To have it made:

1. Download the two STL files.
2. Send them to a 3D printing service. Ask for a material that does not soften in a hot car: ABS, ASA or PETG. PLA can soften in the heat of a car.
3. Put the boards into the case, as described in [hardware/README.md](hardware/README.md#case-assembly):
   1. Put the Pimoroni Pack onto the header pins of the Pico (section 3).
   2. Lay the two boards into the lower half of the case.
   3. Before you close the case, check by eye that the Pico's micro-USB port lines up with the opening in the end wall and that the AUX jack lines up with its opening. The repository does not document the opening positions.
   4. Close the case with the upper half and press the two halves together along the edge until they hold. The repository does not document a screw or clip; check the fit by eye.

Other ready-made cases for this pair of boards can be found on the internet. One example is the Printables model [Pico Audio Case](https://www.printables.com/model/636010-pico-audio-case) by eaftechguy (CC BY 4.0). It is not part of this repository.

With another audio board you need a case for that combination. Find a ready one or design your own.

## 5. Another audio board

The Pimoroni Pack is the board that was verified. Another board works only if it sits on the Pico's pins the same way and uses the same signal pins:

| Signal | Pico 2 W pin |
| --- | --- |
| DATA (I2S data) | GP9 |
| BCK (bit clock) | GP10 |
| LRCK (word clock) | GP11 |
| MUTE | GP22 |

A board that sits on the pins the same way and uses the signal pins above works with the firmware as it is. A board with another pin layout **does not work without rebuilding the firmware**. Changing the firmware is a task for a developer; the steps are in [firmware/README.md](firmware/README.md). The full list of what a suitable board needs is in [hardware/README.md](hardware/README.md). No other board was tested by the project.

## 6. Flash the firmware

Use the BOOTSEL button on the Pico. You do not need any other tool.

1. Unplug the Pico from everything.
2. Hold the BOOTSEL button on the Pico down.
3. While holding the button, plug the Pico into your computer with the USB cable.
4. Release the button. A drive named `RP2350` appears on your computer.
5. Copy the file `ipico-X.Y.uf2` onto the `RP2350` drive.
6. Wait a few seconds. The drive disappears and the board restarts by itself. The firmware is installed.

If the drive does not appear, unplug the cable and start again from step 1. The full instructions, with the checksum check, are in [release/README.md](release/README.md).

## 7. Pair the iPhone

The box is shown to the iPhone as **"MINI iPod"**.

1. Power the box: plug the USB cable into the computer or into the car's USB socket.
2. On the iPhone, open Settings, then Bluetooth. Choose "MINI iPod".
3. The iPhone asks for a six-digit code. Type **012345**.
4. When the pairing is done, the box plays the iPhone's sound through the car.

The code is set in the firmware (`PROBE_BT_PASSKEY` in `firmware/bt/bt.c`). A board built with another code asks for that code instead.

## 8. Connect in the car

1. Plug the USB cable from the box into the car's USB socket.
2. Plug the AUX cable from the box into the car's AUX input.
3. Turn on the car. Switch the radio to iPod mode.
4. Start the music on the iPhone. The track names appear on the radio display.
5. Press Play on the radio if the music does not start. The box does not start the music by itself.

The steering wheel buttons for next and previous work through the radio.

## 9. If the iPhone does not find the box

1. Check that the box has power and that the cables are in the car's sockets.
2. Check that Bluetooth is on on the iPhone.
3. Unplug the USB cable and plug it in again.
4. If the box is still not in the list, or the iPhone does not accept the code, remove the old pairing: on the iPhone open Settings, then Bluetooth, tap the information button next to "MINI iPod", and choose "Forget This Device". Then pair again as in section 7.

If it still does not work, send a log with the steps in [firmware/LOGGING.md](firmware/LOGGING.md).

## 10. Volume

The car's volume is still controlled by the car. After the first phone connection since the box started, the box moves the iPhone's volume towards about 90 % of its range (once per start of the box). It does not change the car's volume. See [firmware/VOLUME.md](firmware/VOLUME.md) for how it works.

## Project history

- **November 2026:** the first tests with a board that imitates an iPod for the radio.
- **Late November 2026:** the radio accepted the box and showed the name of the current song; the next and previous buttons worked.
- **Early December 2026:** the sound started to play through the box over Bluetooth, and AAC audio was added.
- **December 2026:** log levels, a volume adjustment, the first release candidate (1.0-rc1), and then the work on release 1.0.

The full history is in [docs/HISTORY.md](docs/HISTORY.md).

## Read more

- [release/README.md](release/README.md): how to install the firmware, for people who have never built anything.
- [hardware/README.md](hardware/README.md): the parts, the wiring, the case, and how to choose another audio board.
- [firmware/README.md](firmware/README.md): how to build the firmware from the source code.
- [firmware/VOLUME.md](firmware/VOLUME.md): how the box adjusts the phone volume.
- [firmware/LOGGING.md](firmware/LOGGING.md): the log levels and how to send a useful log.
- [tools/README.md](tools/README.md): the helper scripts and the tests.
- [docs/HISTORY.md](docs/HISTORY.md): the full project history.

## License

The code and documents written for this project are released under the MIT License. See [LICENSE](LICENSE). The firmware also contains third-party code under other licenses, including the Raspberry Pi Pico SDK, the Bluetooth stack and the FFmpeg audio decoder. They are listed, with their license texts, in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
