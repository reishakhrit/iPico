# Tools

These are the helper scripts and the tests of the project. They run on a Mac; they are not needed to install the firmware.

## Take a log over Bluetooth

`tools/blelog.py` connects to the box over Bluetooth LE and writes its log to the `logs/` folder. It needs the Python package `bleak`, installed in a virtual environment:

```bash
python3 -m venv tools/.venv
tools/.venv/bin/pip install bleak
tools/.venv/bin/python tools/blelog.py
```

The script finds the device named "MINI iPod", shows the log and sends what you type as console commands. Press Ctrl+C to stop. The first time, macOS asks for Bluetooth permission for the terminal.

If another copy of the script is already running, the new one warns and writes its own file.

For what the log levels mean and what to send with a report, see [../firmware/probe/LOGGING.md](../firmware/probe/LOGGING.md).

## Take a log over a USB-UART adapter

Connect the adapter to GP0, GP1 and GND and open the port with a serial terminal. On macOS, with picocom (installed separately):

```bash
picocom -b 115200 -g logs/test.log /dev/cu.usbmodem<number>
```

Replace the port name with yours. The `logs/` folder is ignored by git.

## Other helper scripts

- `tools/stat_summary.py`: summarises the sound statistics lines of a log.
- `tools/iap_decode.py`: decodes the protocol bytes in a log.
- `tools/music_bridge.py`: connects a Mac's music player to the box for tests without a phone.
- `tools/probe_sweep.py` and `tools/radio_play.py`: test helpers for the USB connection.

## Tests

The host tests run on a Mac without the Pico, from the repository root:

```bash
zsh tools/run_tests.sh
```

The script builds and runs the tests in `firmware/probe/tests/`. It prints one `OK` or `FAIL` line per test, and it exits with 0 only if all tests pass. It needs a C compiler (`cc`) and `python3`. The tests check:

- the protocol parsing and the reply rules;
- the sound buffer and the volume arithmetic;
- the volume adjustment rules;
- the log levels of every log line (the golden table);
- the log file names and the one-copy lock of `blelog.py`.

The tests do not check the Bluetooth radio, the car, or the sound quality. Those need the real hardware.
