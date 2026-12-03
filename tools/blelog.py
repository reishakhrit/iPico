#!/usr/bin/env python3
"""Pico log and console over Bluetooth LE (Nordic UART service), instead of UART/picocom.

Run (from the project root):
    tools/.venv/bin/python tools/blelog.py            # find “MINI iPod”, show the log, write to logs/
    tools/.venv/bin/python tools/blelog.py status # words after options – commands sent immediately after connection
    tools/.venv/bin/python tools/blelog.py --name pico-debug # other Bluetooth name (old debugging build)
    tools/.venv/bin/python tools/blelog.py --once 8 bootsel # one-off: connect, send commands, read the log for 8 s, exit

What is typed on the keyboard (Enter) goes to Pico as a console command (help, status, bt, ...).
Ctrl+C — exit. When the connection breaks, the script reconnects itself.
macOS will ask for Bluetooth permission for Terminal at the first launch.
"""
import asyncio
import threading
import codecs
import datetime
import os
import sys

from bleak import BleakClient, BleakScanner

NAME = "MINI iPod"
NUS_RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"  # recording: commands to Pico
NUS_TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"  # notifications: log from Pico

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOG_DIR = os.path.join(ROOT, "logs")


def open_log():
    os.makedirs(LOG_DIR, exist_ok=True)
    path = os.path.join(LOG_DIR, datetime.datetime.now().strftime("%Y-%m-%d-ble-%H%M%S.log"))
    return open(path, "ab", buffering=0), path


async def find_device():
    print(f"looking for \"{NAME}\" …", flush=True)
    while True:
        dev = await BleakScanner.find_device_by_filter(lambda d, ad: (ad.local_name or d.name) == NAME, timeout=10)
        if dev:
            return dev
        print("I don't see, I repeat (is Pico on? is USB power present?)", flush=True)


async def send(client, text):
    data = (text + "\r").encode()
    # chunks of 20 bytes: safe for any MTU
    for i in range(0, len(data), 20):
        await client.write_gatt_char(NUS_RX, data[i : i + 20], response=False)


_stdin_q = None


def start_stdin_reader(loop):
    """One console input thread for the whole process: commands are not lost on reconnect (earlier the old thread swallowed the first command after it)."""
    global _stdin_q
    _stdin_q = asyncio.Queue()

    def run():
        while True:
            line = sys.stdin.readline()
            if line == "":
                loop.call_soon_threadsafe(_stdin_q.put_nowait, None)
                return
            loop.call_soon_threadsafe(_stdin_q.put_nowait, line.rstrip("\n"))

    threading.Thread(target=run, daemon=True).start()


async def stdin_lines():
    while True:
        line = await _stdin_q.get()
        if line is None:
            return
        yield line


async def session(first_cmds, logf, once=None):
    dev = await find_device()
    print(f"connecting to {dev.name} [{dev.address}] …", flush=True)
    gone = asyncio.Event()

    def on_disc(_):
        gone.set()

    dec = codecs.getincrementaldecoder("utf-8")("replace")  # the symbol may arrive in halves in two packets

    def on_data(_, data: bytearray):
        sys.stdout.write(dec.decode(bytes(data)))
        sys.stdout.flush()
        logf.write(bytes(data))

    async with BleakClient(dev, disconnected_callback=on_disc) as client:
        await client.start_notify(NUS_TX, on_data)
        print("connected; the log goes below, commands from the keyboard\n", flush=True)
        for c in first_cmds:
            await send(client, c)

        async def typer():
            async for line in stdin_lines():
                if line.strip():
                    await send(client, line.strip())

        if once is not None:  # one-shot mode: we do not read the keyboard, we wait N seconds or a connection break
            try:
                await asyncio.wait_for(gone.wait(), timeout=once)
            except asyncio.TimeoutError:
                pass
            return
        t = asyncio.create_task(typer())
        await gone.wait()
        t.cancel()
    print("\nLost connection", flush=True)


async def main():
    global NAME
    args = sys.argv[1:]
    once = None
    start_stdin_reader(asyncio.get_running_loop())
    while len(args) >= 2 and args[0] in ("--name", "--once"):
        if args[0] == "--name":
            NAME = args[1]
        else:
            once = float(args[1])
        args = args[2:]
    cmds = args
    logf, path = open_log()
    print(f"log is written to {path}", flush=True)
    if once is not None:
        await session(cmds, logf, once)
        return
    while True:
        try:
            await session(cmds, logf)
        except asyncio.CancelledError:
            raise
        except Exception as e:  # break, Pico rebooted, etc.
            print(f"error: {e!r}; retry in 2 s", flush=True)
        cmds = []
        await asyncio.sleep(2)


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        print("\nQuit")
