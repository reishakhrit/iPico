#!/usr/bin/env python3
"""Check of the “Y-cable” mode (the pl2303 USB mode of ipico) on the bench: sends to the serial port
RequestiPodName (FF 55 02 00 07 F7) and prints the answer in hex.

Use: python3 tools/serial_iap_ping.py /dev/cu.usbserial-XXXX
Expected: ff 55 0e 00 08 69 70 6f 64 2d 67 61 64 67 65 74 00 a5  (ReturniPodName “ipod-gadget”)
No third-party libraries (termios from the standard library).
"""
import os
import sys
import termios
import time


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    fd = os.open(argv[1], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        attrs = termios.tcgetattr(fd)
        attrs[0] = 0                                   # iflag
        attrs[1] = 0                                   # oflag
        attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        attrs[3] = 0                                   # lflag
        attrs[4] = attrs[5] = termios.B19200
        termios.tcsetattr(fd, termios.TCSANOW, attrs)
        termios.tcflush(fd, termios.TCIOFLUSH)
        req = bytes([0xFF, 0x55, 0x02, 0x00, 0x07, 0xF7])
        os.write(fd, req)
        print("sent:", req.hex(" "))
        got = b""
        deadline = time.time() + 2.0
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
        return 0 if got.startswith(b"\xff\x55\x0e\x00\x08") else 1
    finally:
        os.close(fd)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
