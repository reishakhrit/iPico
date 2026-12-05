#!/usr/bin/env python3
"""Summary of STAT lines from the Pico log (tools/blelog.py): A2DP packet loss, pauses, ring underruns, load.

    python3 tools/stat_summary.py log-file [label]

STAT lines come every 10 s (radio, decoder, loop, ring). The summary is computed over all periods of the file;
Repeats of the same period (history when connected) are discarded by the time stamp.
"""
import re
import sys


def parse(path):
    periods = {}
    ts_re = re.compile(r"^\s*(\d+)\s+STAT (.+?):(.*)$")  # kinds may have words and parentheses
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = ts_re.match(line.rstrip("\n"))
            if not m:
                continue
            ts, kind, rest = int(m.group(1)), re.sub(r"\s*\(.*?\)", "", m.group(2)).strip(), m.group(3)
            key = ts // 5_000_000  # four lines of the period are printed in a row, the difference < 5 s
            periods.setdefault(key, {})[kind] = rest
    return [periods[k] for k in sorted(periods)]


def num(rest, name):
    m = re.search(name + r"=(-?\d+(?:\.\d+)?)", rest)
    return float(m.group(1)) if m else None


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    label = argv[2] if len(argv) > 2 else argv[1]
    allper = parse(argv[1])
    # periods without packets (music was not playing) are not included in the summary: otherwise zeros would skew the average.
    per = []
    idle = 0
    for p in allper:
        r = p.get("radio")
        if r is not None and num(r, "packets") == 0:
            idle += 1
            continue
        per.append(p)
    if idle:
        print(f"(periods without music excluded: {idle})")
    lost, gaps50, maxint, dec_load, dec_max, loop_max, loop_slow, lvl_min, pkts = [], [], [], [], [], [], [], [], []
    under = []
    for p in per:
        r = p.get("radio")
        if r:
            lost.append(num(r, "lost"))
            gaps50.append(num(r, r"pauses>50 ms"))
            m = re.search(r"max=(\d+)", r)
            maxint.append(int(m.group(1)) if m else 0)
            pkts.append(num(r, "packets"))
        d = p.get("AAC decoder") or p.get("SBC decoder") or p.get("decoder")
        if d:
            dec_load.append(float(re.search(r"load=([\d.]+)%", d).group(1)))
            dec_max.append(int(re.search(r"max=(\d+)", d).group(1)))
        c = p.get("loop")
        if c:
            loop_max.append(int(re.search(r"max-us=(\d+)", c).group(1)))
            loop_slow.append(num(c, r"pauses>20 ms"))
        k = p.get("ring")
        if k:
            m = re.search(r"level=\[(-?\d+)\.\.(-?\d+)\]", k)
            if m:
                lvl_min.append(int(m.group(1)))
            under.append(num(k, "underruns"))
    n = len(lost)
    print(f"== {label}: periods of 10 s: {n}")
    if not n:
        print("no STAT lines")
        return 1
    tot = sum(lost)
    print(f"packets lost: total {int(tot)}, average {tot / n:.1f} per 10 s, maximum per period {int(max(lost))};"
          f" lossless periods: {sum(1 for x in lost if x == 0)} of {n}")
    print(f"pauses between packets >50 ms: total {int(sum(gaps50))}; longest pause {max(maxint) / 1000:.0f} ms")
    if under:
        print(f"ring underruns: {int(under[0])} → {int(under[-1])} (during the measurement period +{int(under[-1] - under[0])});"
              f"minimum level of {min(lvl_min)} frames")
    if dec_load:
        print(f"decoder: average load {sum(dec_load) / len(dec_load):.1f} %, maximum per packet {max(dec_max)} us")
    if loop_max:
        print(f"main loop: longest pause {max(loop_max) / 1000:.1f} ms, pauses >20 ms total {int(sum(loop_slow))}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
