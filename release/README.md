# iPico: how to install the firmware

This page is for someone who has never built anything. You need one file, a Raspberry Pi Pico 2 W, a computer and a USB cable. You do not need to build or compile any code.

Note: this page describes the release it is attached to. The file names and the checksum are in that release.

## What the files are

| File | What it is |
|---|---|
| `ipico-X.Y.uf2` | The firmware of this release (X.Y is its version number). This is the file you copy onto the board. |
| `README.md` | This page. |
| `LICENSE` | The license of the project's own code (MIT). |
| `THIRD_PARTY_NOTICES.md` | The licenses of the parts that other people wrote and that are included in the firmware. |

SHA-256: see the `.sha256` file of this release, `ipico-X.Y.uf2.sha256`.

## Put the firmware on the board

Use only the BOOTSEL button on the board. Do not use any other method.

1. Unplug the Pico from everything.
2. Hold the BOOTSEL button on the Pico down.
3. While holding the button, plug the Pico into your computer with the USB cable.
4. Release the button. A drive named `RP2350` appears on your computer.
5. Copy the file `ipico-X.Y.uf2` onto the `RP2350` drive.
6. Wait a few seconds. The drive disappears and the board restarts by itself. The firmware is installed.

If the drive does not appear, unplug the cable and start again from step 1.

## Check that the file is right

Compare the checksum of the file you downloaded with the SHA-256 value in the `.sha256` file of this release, `ipico-X.Y.uf2.sha256`. On macOS and Linux, run `shasum -a 256 ipico-X.Y.uf2`. On Windows, run `certutil -hashfile ipico-X.Y.uf2 SHA256` (not tested by the project). If the values differ, download the file again.

## Connect it to the car

You need two cables:

- A **USB cable with data lines** from the Pico to the car's USB socket.
- A **3.5 mm AUX cable** from the audio board to the car's AUX input.

Plug in both cables. Turn on the car, switch the radio to iPod mode and start the music on your iPhone. The radio display should show the track names (see the photo in the main README).

## What to expect

- The box works with an iPhone only.
- Phone calls stay on the phone. The box plays music only.
- The volume of the radio is still controlled by the car. See [VOLUME.md](https://github.com/reishakhrit/iPico/blob/master/firmware/VOLUME.md) for what the box does with the phone volume.
- If something does not work, see [LOGGING.md](https://github.com/reishakhrit/iPico/blob/master/firmware/LOGGING.md) for how to send a useful log.

## License

The project's own code is released under the MIT License (see `LICENSE`). Third-party parts keep their own licenses, which are listed in `THIRD_PARTY_NOTICES.md`. The Bluetooth stack and the wireless driver come with terms for Raspberry Pi hardware. The AAC audio decoder is under the LGPL; its source code is published in this repository.
