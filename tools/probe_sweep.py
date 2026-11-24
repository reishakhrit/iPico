#!/usr/bin/env python3
"""Automatic search of answers probe (firmware probe_uni) with log observation.

For each option: sends the option's commands to the Pico console, waits N seconds and looks into the log
picocom, did car send anything other than IdentifyDeviceLingoes repeats (00:13).
As soon as the car sends a new command, the search stops and prints what worked.

Use (from the terminal tab, because you need access to the port):
  python3 tools/probe_sweep.py <console port> <picocom log file> [seconds per variant] [first variant, 1…]
  python3 tools/probe_sweep.py /dev/cu.usbmodem5ACC0548101 logs/2026-11-24-car-uni.log 5
Options — the list of VARIANTS below (each is a set of console commands).
"""
import os
import re
import sys
import time

# iAP ACK statuses: 00 success, 02 command error, 04 wrong parameter, 05 unknown ID,
# The 06 command is executed, 07 is not authenticated, 10 is unavailable in this mode, 11 is an incorrect accessory resistor.
VARIANTS = [
    ["rule clear", "delay 30"],                                   # Original: built-in ACK 00
    ["rule clear", "rule 00 13 =>"],                              # stay silent
] + [
    ["rule clear", f"rule 00 13 => 00 02 {st:02X} 13"] for st in
    (0x02, 0x04, 0x05, 0x06, 0x07, 0x10, 0x11)
] + [
    ["rule clear", "rule 00 13 => 00 02 00 13 | 00 14 delay 50"],  # ACK + GetDevAuthenticationInfo
    ["rule clear", "rule 00 13 => 00 02 00 13 | 00 00 delay 50"],  # ACK + RequestIdentify
    ["rule clear", "delay 5"],
    ["rule clear", "delay 150"],
    ["rule clear", "delay 500"],
    ["rule clear", "delay 30", "lines 02"],
    ["rule clear", "lines 01"],
    ["rule clear", "lines 80"],
    ["rule clear", "lines 00", "vreg 8484 ff", "vreg 8383 ff", "reconnect"],
    ["rule clear", "vreg clear", "lines 83", "reconnect"],
]

NEW_CMD = re.compile(r"iap< (?!00:13 )([0-9A-F]{2}:[0-9A-F]{2,4})")


def send(fd, cmd):
    os.write(fd, (cmd + "\r").encode())
    time.sleep(0.3)


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    port, logpath = argv[1], argv[2]
    wait = float(argv[3]) if len(argv) > 3 else 5.0
    start = int(argv[4]) - 1 if len(argv) > 4 else 0
    fd = os.open(port, os.O_WRONLY | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        with open(logpath, "r", errors="replace") as log:
            log.seek(0, os.SEEK_END)
            for i, cmds in enumerate(VARIANTS):
                if i < start:
                    continue
                print(f"[{i + 1}/{len(VARIANTS)}] " + " ; ".join(cmds), flush=True)
                for c in cmds:
                    send(fd, c)
                if any(c.startswith("reconnect") for c in cmds):
                    time.sleep(3)
                log.read()  # discard what was before the option
                t_end = time.time() + wait
                seen13 = 0
                while time.time() < t_end:
                    chunk = log.read()
                    if chunk:
                        seen13 += chunk.count("iap< 00:13")
                        m = NEW_CMD.search(chunk)
                        if m:
                            print(f"\n*** New from car: {m.group(0)} — variant: {cmds}")
                            return 0
                    time.sleep(0.2)
                print(f"unchanged (IdentifyDeviceLingoes x{seen13})", flush=True)
        print("\nNo variant moved the car further than 00:13.")
        return 1
    finally:
        send(fd, "rule clear")
        os.close(fd)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
