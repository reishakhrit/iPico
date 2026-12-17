# Hardware

The box is a Raspberry Pi Pico 2 W with an audio board on top. It takes its power from the car's USB socket, and it sends the sound to the car's AUX input.

## Parts

| Part | What it does | Notes |
|---|---|---|
| Raspberry Pi Pico 2 W | Runs the firmware | With a pin header. The firmware is built for this board. |
| Pimoroni Pico Audio Pack (PIM544) | Turns the digital sound into an analog signal | Stereo output on a 3.5 mm jack. It is the board that was tested. |
| USB cable, A to micro-B, with data lines | Connects the box to the car's USB socket | The cable must carry data, not only power. |
| 3.5 mm AUX cable | Connects the audio board to the car's AUX input | |
| USB-UART adapter (optional) | Reads the log over a cable | Check that its logic level is 3.3 V before you connect it. The log can also be read over Bluetooth with the helper script in [../tools/README.md](../tools/README.md). |

## Wiring

Most connections are made by the audio board itself. The firmware uses these pins of the Pico 2 W:

| Pico 2 W pin | Function | Connected to |
|---|---|---|
| GP9 | I2S data | Audio board |
| GP10 | I2S bit clock | Audio board |
| GP11 | I2S word clock | Audio board |
| GP22 | Mute output of the Pack | Audio board (meaning of 0 and 1 not verified) |
| GP0 (UART0 TX) | Log and console, 115200 baud | USB-UART adapter RX (optional) |
| GP1 (UART0 RX) | Console input | USB-UART adapter TX (optional) |
| GND | Ground | Audio board and USB-UART adapter |

Check the orientation of the Pico on the Pack before you power it. The connector has no key, and a board turned by 180 degrees gives no sound (found on the test setup).

## Case

There are two options.

1. **The design in this repository.** The 3D models are in `hardware/enclosures/printable/`: `case_lower.stl` and `case_upper.stl`. The picture is `hardware/enclosures/printable/case.png`. These files are licensed under the MIT License, like the rest of the project.
2. **A ready design by another author.** The Printables model [Pico Audio Case](https://www.printables.com/model/636010-pico-audio-case) by eaftechguy is licensed under CC BY 4.0 (Creative Commons Attribution 4.0). It is not part of this repository and its files are not copied here.

### Case assembly

The steps for the design in this repository. The repository documents the STL files, the picture and the board dimensions; it does not document the opening positions or the joint of `case_lower.stl` and `case_upper.stl`, so those points are checked by eye.

1. Put the Pimoroni Pack onto the header pins of the Pico 2 W (see [../README.md](../README.md), section 3).
2. Lay the two boards into the lower half of the case.
3. Before you close the case, check by eye that the Pico's micro-USB port lines up with the opening in the end wall of the case (the picture `case.png` shows an opening at one end), and that the AUX jack of the Pack lines up with its opening. The Pico's micro-USB connector protrudes beyond the top edge of the Pico board, and the Pack's 3.5 mm jack protrudes about 3.1 mm beyond the board edge (see `docs/enclosure-dimensions.md`).
4. The case also has a round hole in the top and round holes in the side (`case.png`). The repository does not document their use; check by eye that nothing presses on the boards through them.
5. Close the case with the upper half and press the two halves together along the edge until they hold. The repository does not document a screw or clip for this design; check the fit by eye before you print a second time.
6. Keep the case wall clear of the Pico's antenna, which is at the lower edge of the Pico board (`docs/enclosure-dimensions.md`).

## How to choose another audio board (DAC)

The firmware sends the sound as a standard digital stream (I2S). Another board can be used if it meets all of these points:

- It has an I2S digital input with three signal pins: data, bit clock and word clock.
- It needs no master clock (MCLK) from the Pico.
- It needs no setup over I2C or SPI: it works with its default settings.
- Its logic level is 3.3 V.
- It has a line-level stereo output (a 3.5 mm jack, or left, right and ground pins).
- It accepts standard I2S with 16 bits and 44.1 kHz.

These boards are **not** suitable: USB DACs, Bluetooth receiver boards, speaker amplifier boards of the MAX98357 kind, and DACs that need a master clock or an I2C configuration.

The Pimoroni Pico Audio Pack (PCM5100A) is the board that was tested. Other boards of the same family (PCM510x) are expected to work, but they were not tested. The checklist above is the project's working list; it was not verified on any other board.

## Source of the pin list

`firmware/audio_out.c` (data on GP9, bit clock on GP10, word clock on GP11) and `firmware/i2s_out.pio`.
