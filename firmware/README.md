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

- **USB and the radio:** `usbmode.c`, `ipod_usb.c`, `pl2303/` (the USB cable of the radio, a PL2303 bridge: `pl2303.c` is the core, `pl2303_usb.c` the USB class driver, `pl2303_desc.c` the descriptors, `pl2303_vendor.c` the vendor requests), `iap/` (the iAP protocol: `iap.c` receives, `iap_send.c` sends, `iap_packet.c` builds and parses packets, `iap_general.c` answers the General commands), `rules.c`, `console/` (the console commands: `console.c` runs a command, `console_info.c` has help and status, `console_boot.c` the startup script, `console_cmds.c` the commands with their own parameters).
- **Bluetooth:** `bt/` (the Bluetooth glue: `bt.c` is the core, `bt_link.c` the link with the phone and the Mac, `bt_ams.c` the Apple Media Service, `bt_order.c` the track order from the radio, `bt_vr.c` the phone volume adjustment, `bt_nus.c` the console and the log over Bluetooth LE), `a2dp/` (the sound: `a2dp.c` is the core and the connection, `a2dp_codec.c` the choice between AAC and SBC, `a2dp_media.c` the decoding and the statistics, `a2dp_trace.c` and `a2dp_avrcp.c` diagnostics), `ams.c` (the track names and remote commands), `ext/` (the track information for the radio: `ext.c` is the core, `ext_remote.c` answers the commands of the radio, `ext_reply.c` the answers that come later, `ext_send.c` builds the packets).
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
