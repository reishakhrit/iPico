#!/usr/bin/env python3
"""Tests for the host tools against the real log line formats (IPICO-167).

The tools read the probe log (picocom or BLE). The lines below are copied from the 06.12 logs (logs/2026-12-06-ble-*.log)
or are written exactly as the firmware prints them (log_line format strings in firmware/probe/*.c, the anomaly text in
anomaly.c, log_trace in log.c). Checked here:
  music_bridge.py  the MARK CTRL events and the track number; the transliteration of track titles for the console;
  iap_decode.py    the trace line format (log_trace), the iAP packet framing and checksum, the lingo/command names;
  probe_sweep.py   the iAP commands that the sweep sends after a received command;
  radio_play.py    the iAP packet built for the radio test (framing and checksum);
  stat_summary.py  STAT periods with an anomaly line and the 60 s summary line in the same log.

Python 3 standard library only. Run:  python3 tools/test_log_tools.py
Exit code 0 means all checks passed.
"""

import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import iap_decode  # noqa: E402
import music_bridge  # noqa: E402
import probe_sweep  # noqa: E402
import radio_play  # noqa: E402
import stat_summary  # noqa: E402

failures = 0
checks = 0


def check(cond, msg):
    global failures, checks
    checks += 1
    if not cond:
        failures += 1
        print("FAIL: " + msg)


# ---------------------------------------------------------------- music_bridge.py

def test_music_bridge():
    # real lines from logs/2026-12-06-ble-170944.log
    m = music_bridge.CTRL_RE.search("   5460003 MARK CTRL ext_on 0")
    check(m is not None and m.group(1) == "ext_on", "MARK CTRL ext_on is read as the event ext_on")
    m = music_bridge.CTRL_RE.search("   7297938 MARK CTRL repeat 2")
    check(m is not None and m.group(1) == "repeat", "MARK CTRL repeat is read as the event repeat")
    m = music_bridge.CTRL_RE.search("   7472917 MARK CTRL track 0")
    check(m is not None and m.group(1) == "track", "MARK CTRL track is read as the event track")
    t = music_bridge.TRACK_RE.search("   7472917 MARK CTRL track 0")
    check(t is not None and t.group(1) == "0", "MARK CTRL track 0 gives track number 0")
    check(music_bridge.CTRL_RE.search("   5008366 iap< 00:13 IdentifyDeviceLingoes len=12") is None,
          "an iAP line is not a control event")
    check(music_bridge.CTRL_RE.search("   1000000 MARK BT AMS 2/2 \"x\"") is None,
          "an AMS line is not a control event")
    check(music_bridge.TRACK_RE.search("   7472917 MARK CTRL next") is None,
          "a next event has no track number")

    # track titles go to the console as printable ASCII
    check(music_bridge.clean("Привет Mädchen €") == "Privet Maedchen _", "Cyrillic and umlauts are transliterated, others _")
    check(music_bridge.clean("") == "-", "an empty title is shown as -")
    check(music_bridge.clean("a" * 70) == "a" * 60, "a title is cut to 60 characters by default")
    check(music_bridge.clean("abc", n=0) == "-", "a zero length is shown as -")


# ---------------------------------------------------------------- iap_decode.py

def ip_frame(payload, cs_ok=True):
    """iAP short frame: 0x55, length, data, checksum (the sum of length and data plus the checksum is 0 mod 256)."""
    body = bytes([len(payload)]) + bytes(payload)
    cs = (0x100 - sum(body)) & 0xFF
    if not cs_ok:
        cs = (cs + 1) & 0xFF
    return bytes([0x55]) + body + bytes([cs])


def test_iap_decode():
    # log_trace line: stamp, direction, then the hex bytes (log.c)
    m = iap_decode.TRACE_RE.match("   5008366 < 55 03 00 13 00 EA")
    check(m is not None and m.group(2) == "<", "a trace line from log_trace is read")
    check(m is not None and m.group(3).split() == ["55", "03", "00", "13", "00", "EA"],
          "the trace line keeps the hex bytes in order")
    check(iap_decode.TRACE_RE.match("   5008366 > 55 03 00 13 00 EA") is not None, "outgoing trace direction is read")
    check(iap_decode.TRACE_RE.match("   5008366 iap< 00:13 IdentifyDeviceLingoes len=12") is None,
          "an iAP decoded line is not a trace line")

    # framing: short and long form, and a bad checksum
    p = b"\x00\x13\x00"                        # lingo 00, command 0x13, one parameter byte 0x00
    check(iap_decode.parse_packets(ip_frame(p)) == [p], "a short iAP frame gives its payload")
    check(iap_decode.parse_packets(bytes([0x55, 0x03, 0x00, 0x13, 0x00, 0xEA])) == [p],
          "the frame from the sample trace line gives 00 13 00")
    long_body = bytes([0x00, 0x00, 0x03]) + p
    cs = (0x100 - sum(long_body)) & 0xFF
    check(iap_decode.parse_packets(bytes([0x55]) + long_body + bytes([cs])) == [p],
          "a long iAP frame (0x00 marker, 16-bit length) gives its payload")
    check(iap_decode.parse_packets(ip_frame(p, cs_ok=False)) == [None], "a bad checksum is reported as None")

    # names of the commands that appear in the real log
    name = iap_decode.describe(bytes([0x00, 0x13, 0x00]))[0]
    check(name == "00:13 IdentifyDeviceLingoes", "00 13 is IdentifyDeviceLingoes, got %r" % name)
    name = iap_decode.describe(bytes([0x04, 0x00, 0x13, 0x00]))[0]
    check(name == "04:0013 ExtRemote", "the extended lingo 04 is named with its command, got %r" % name)


# ---------------------------------------------------------------- probe_sweep.py

def test_probe_sweep():
    # the sweep sends the next command after a received iAP command (not 00:13, the identify)
    check(probe_sweep.NEW_CMD.findall("   5041098 iap< 00:28 RetAccessoryInfo len=5") == ["00:28"],
          "a received 00:28 is a new command")
    check(probe_sweep.NEW_CMD.findall("   5008366 iap< 00:13 IdentifyDeviceLingoes len=12") == [],
          "the identify command 00:13 is not sent again")
    check(probe_sweep.NEW_CMD.findall("   6822743 iap> 00:0C ReturniPodSerialNum trx=-0 len=9") == [],
          "the probe's own replies (iap>) are not commands")
    check(probe_sweep.NEW_CMD.findall("   1 iap< 00:28 a iap< 00:0C b") == ["00:28", "00:0C"],
          "two commands on one text give both")


# ---------------------------------------------------------------- radio_play.py

def test_radio_play():
    pkt = radio_play.packet(b"\x01\x02")
    check(pkt == bytes.fromhex("ff55020102fb"), "packet of 01 02 is ff 55 02 01 02 fb, got %s" % pkt.hex())
    for payload in (b"", b"\x00", b"\x04\x00\x13\x00", bytes(range(200))):
        pkt = radio_play.packet(payload)
        check(pkt[:2] == b"\xff\x55", "packet starts with ff 55")
        check(pkt[2] == len(payload), "packet length byte is the payload length")
        check(sum(pkt[2:]) & 0xFF == 0, "packet checksum makes the sum of length and data zero mod 256")


# ---------------------------------------------------------------- stat_summary.py with anomaly and summary lines

def test_stat_summary_with_anomaly_and_summary():
    lines = [
        "  10000000 STAT radio (A2DP): packets=500 (50.0/s) lost=3 interval-us avg=20000 max=30000 pauses>50 ms=2 "
        "frames per packet=2.0 bytes per s=12000",
        "  10000100 STAT SBC decoder: per-packet-us avg=120 max=350 load=12.5% bad-frames=0 zeros=0 good=500",
        "  10000200 MARK AUDIO anomaly: underrun x2, overrun x1 (total underrun 17, overrun 3, suppressed 4)",
        "  10000300 STAT summary 60 s: packets=3000 lost=18 pauses>50 ms=12 longest-gap=180 ms underruns=17 "
        "overruns=3 frames-lost=0",
        "  10000400 STAT total since stream start (60 s): packets=3000 lost=18 (0.600%) pauses>50 ms=12 longest-pause=180 ms",
    ]
    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "log.txt")
        with open(path, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
        periods = stat_summary.parse(path)
    check(len(periods) == 1, "one period from the lines of one 5 s window, got %d" % len(periods))
    p = periods[0] if periods else {}
    check("MARK AUDIO anomaly" not in " ".join(p.keys()) and not any("anomaly" in k for k in p),
          "the anomaly line is not a STAT kind")
    check("summary 60 s" in p, "the 60 s summary is read as a STAT kind (kinds: %s)" % sorted(p))
    check("total since stream start" in p, "the total line is read (parentheses removed from the kind)")
    check(stat_summary.num(p.get("summary 60 s", ""), "lost") == 18.0, "summary lost=18 is read")
    check(stat_summary.num(p.get("radio", ""), "lost") == 3.0, "radio lost=3 is read")


def main():
    test_music_bridge()
    test_iap_decode()
    test_probe_sweep()
    test_radio_play()
    test_stat_summary_with_anomaly_and_summary()
    print("%d check(s), %d failed" % (checks, failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
