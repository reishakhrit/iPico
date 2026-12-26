# Firmware: how to build it

This page is for building the firmware from the source code. If you only want to install the firmware, use the release guide: [../release/README.md](../release/README.md).

## What you need

- The Pico SDK version 2.3.1, with its submodules, in a folder of your choice (see the settings in `env.sh`).
- The Arm GNU toolchain 14.2 (arm-none-eabi).
- CMake and make.
- A computer with macOS was used for the build. Linux and Windows were not tested.

The whole repository is small (a few megabytes), so `git clone` is quick.

## Build

From the repository root:

```bash
source env.sh
cmake -S firmware -B firmware/build
make -C firmware/build
```

The build makes the release firmware `ipico`. The firmware file is written to `firmware/build/ipico.uf2`.

The build reads two paths from `env.sh`: `PICO_SDK_PATH` and `PICO_TOOLCHAIN_PATH`. Change them if your folders are different.

## How the firmware is organised

The firmware is one program in `firmware/`. These are the main parts:

- **USB and the radio:** `usbmode.c`, `ipod_usb.c`, `pl2303.c`, `iap.c`, `rules.c`, `console.c`.
- **Bluetooth:** `bt/` (the Bluetooth glue: `bt.c` is the core, `bt_link.c` the link with the phone and the Mac, `bt_ams.c` the Apple Media Service, `bt_order.c` the track order from the radio, `bt_vr.c` the phone volume adjustment, `bt_nus.c` the console and the log over Bluetooth LE), `a2dp.c` (the sound), `ams.c` (the track names and remote commands), `ext.c` (the track information for the radio).
- **Sound:** `audio_out.c`, `audio_ring.c`, `i2s_out.pio` (the digital output), `aac/aac_dec.c`, `aac/aac_latm.c` (the AAC decoder, with the FFmpeg code in `aac/ffmpeg/`).
- **Volume:** `vol_ramp.c` (the phone volume adjustment). See [VOLUME.md](VOLUME.md).
- **Log and failures:** `log.c`, `loglevel.c`, `rec.c`, `crashlog.c`. See [LOGGING.md](LOGGING.md).

The sound codec is AAC-LC (decoded by an FFmpeg-based fixed-point decoder), offered by default. The iPhone offers one AAC profile (MPEG-2 AAC LC, 44.1 kHz, stereo, up to 256 kbit/s). SBC is the fallback: if AAC fails (the phone refuses or the decoder does not start), the box uses SBC until reboot or `aac on`. See [../docs/aac.md](../docs/aac.md).

The release file `ipico-X.Y.uf2` is the `ipico.uf2` built from the release tag, renamed.

Music starts with the radio's Play button; the box does not start playback by itself (autoplay is off by default).

## Console

The box accepts commands over the serial port or over Bluetooth LE. Type `help` for the full list. Some useful commands:

- `status`: the version, the build date and time, the free memory and the phone volume.
- `log level 0|1|2`: the amount of log that is printed (see [LOGGING.md](LOGGING.md)).
- `bt status`: the Bluetooth state.
- `rec` and `crashlog`: the recorder and the failure log.
- `reconnect [ms]`: disconnects and reconnects the USB device.

## Tests

The host tests run on a Mac without the Pico:

```bash
zsh tools/run_tests.sh
```

See [../tools/README.md](../tools/README.md) for what the tests check.

## Other documents

- [../docs/HISTORY.md](../docs/HISTORY.md): the project history.
- [../hardware/README.md](../hardware/README.md): the parts and the wiring.
