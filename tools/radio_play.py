#!/usr/bin/env python3
"""Head unit imitation over USB (Pico in “Y-cable” pl2303 mode): sends the same iAP packets to the serial port,
what the car sends at launch, and prints Pico responses in hex.

  1) General lingo EnterRemoteUIMode (the head unit enables iPod mode):  FF 55 02 00 05 F9
  2) Extended lingo PlayControl, code 01 “switch” (as in the car):  FF 55 04 04 00 29 01 CE
     (0A code for “play”, 0B for “pause”: spare if phone is already playing and “switch” pauses)

Usage: python3 tools/radio_play.py /dev/cu.usbserial-XXXX [toggle|play|pause|next|prev]
No third-party libraries. The phone gets the command over AMS (Bluetooth), the sound goes over A2DP.
"""
import os
import sys
import termios
import time

CODES = {"toggle": 0x01, "play": 0x0A, "pause": 0x0B, "next": 0x08, "prev": 0x09}


def packet(payload: bytes) -> bytes:
    """iAP packet: FF 55, length, data, checksum (sum of length and data + CS = 0 modulo 256)."""
    body = bytes([len(payload)]) + payload
    cs = (0x100 - sum(body)) & 0xFF
    return b"\xff\x55" + body + bytes([cs])


def send_and_listen(fd, data: bytes, wait: float):
    os.write(fd, data)
    print("sent:", data.hex(" "))
    got = b""
    deadline = time.time() + wait
    while time.time() < deadline:
        try:
            chunk = os.read(fd, 256)
        except BlockingIOError:
            chunk = b""
        if chunk:
            got += chunk
        else:
            time.sleep(0.02)
    print("received:", got.hex(" ") if got else "(nothing)")
    return got


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    action = argv[2] if len(argv) > 2 else "toggle"
    if action not in CODES:
        print("action:", ", ".join(CODES))
        return 2
    fd = os.open(argv[1], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        attrs = termios.tcgetattr(fd)
        attrs[0] = 0
        attrs[1] = 0
        attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        attrs[3] = 0
        attrs[4] = attrs[5] = termios.B19200
        termios.tcsetattr(fd, termios.TCSANOW, attrs)
        termios.tcflush(fd, termios.TCIOFLUSH)
        # 1. The head unit enables iPod mode
        enter = packet(bytes([0x00, 0x05]))
        assert enter == bytes.fromhex("ff5502 0005f9".replace(" ", "")), enter.hex()
        send_and_listen(fd, enter, 1.5)
        # 2. PlayControl
        play = packet(bytes([0x04, 0x00, 0x29, CODES[action]]))
        if action == "toggle":
            assert play == bytes.fromhex("ff55040400290 1ce".replace(" ", "")), play.hex()
        send_and_listen(fd, play, 2.0)
        return 0
    finally:
        os.close(fd)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
