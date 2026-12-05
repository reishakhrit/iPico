#!/usr/bin/env python3
"""Test for tools/stat_summary.py (IPICO-153).

Feeds one 10 s period of STAT lines, written exactly as the firmware prints
them (firmware/probe/a2dp.c, audio_out.c, the translated format strings), to
the summary script and checks the figures it prints. The lines of one period
share a time stamp window (the script groups lines within 5 s, in us).

Python 3 standard library only. Run:  python3 tools/test_stat_summary.py
Exit code 0 means all checks passed.
"""

import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "stat_summary.py")

# Firmware STAT lines of one period (time stamp in us, first column of the log).
PERIOD = [
    "10000000 STAT radio (A2DP): packets=500 (50.0/s) lost=3 interval-us avg=20000 max=30000 "
    "pauses>50 ms=2 frames per packet=2.0 bytes per s=12000",
    "10000100 STAT SBC decoder: per-packet-us avg=120 max=350 load=12.5% bad-frames=0 zeros=0 good=500",
    "10000200 STAT ring: level=[100..200] adjustment=+0.010% underruns=5 overruns=0 frames-lost=0 "
    "jumps>8=0 peak=0 frequency=44100",
    "10000300 STAT loop: passes=1000 avg-us=50 max-us=900 pauses>20 ms=1",
]

# Output lines that must appear (the figures of the period above).
EXPECTED = [
    "== test: periods of 10 s: 1",
    "packets lost: total 3, average 3.0 per 10 s, maximum per period 3",
    "pauses between packets >50 ms: total 2; longest pause 30 ms",
    "ring underruns: 5 → 5",
    "decoder: average load 12.5 %, maximum per packet 350 us",
    "main loop: longest pause 0.9 ms, pauses >20 ms total 1",
]


def run(lines):
    with tempfile.TemporaryDirectory() as tmp:
        log = os.path.join(tmp, "stat.log")
        with open(log, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
        proc = subprocess.run([sys.executable, TOOL, log, "test"],
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              universal_newlines=True)
        return proc.returncode, proc.stdout + proc.stderr


def main():
    failures = 0
    code, output = run(PERIOD)
    if code != 0:
        print("FAIL  summary exit code %d" % code)
        failures += 1
    for line in EXPECTED:
        if line in output:
            print("OK    %s" % line)
        else:
            print("FAIL  missing line: %s" % line)
            failures += 1
    if failures:
        print("----- output -----")
        print(output)
    print("%d check(s), %d failed" % (len(EXPECTED) + 1, failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
