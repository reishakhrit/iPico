#!/usr/bin/env python3
"""Probe log parsing (picocom -g output).

Trace lines:  \"<us> < 09 00 55 ...\"  — HID report from the radio (SET_REPORT)
                \"<us> > 01 00 55 ...\"  — HID report from the radio probe (endpoint 0x83)
                \"<us> { FF 55 ...\"     — serial iAP bytes from the radio (probe_pl2303)
                \"<us> } FF 55 ...\"     — serial iAP bytes from the radio probe
The other lines (USB ..., MARK ..., iap< ...) are printed as is, with a mark.

Usage: python3 tools/iap_decode.py logs/<file>.log [--trace-only]
No third-party libraries. Packet format: docs/iap-interface.md.
"""
import re
import sys

GENERAL = {
    0x00: "RequestIdentify", 0x02: "ACK", 0x03: "RequestRemoteUIMode", 0x04: "ReturnRemoteUIMode",
    0x05: "EnterRemoteUIMode", 0x06: "ExitRemoteUIMode", 0x07: "RequestiPodName", 0x08: "ReturniPodName",
    0x09: "RequestiPodSoftwareVersion", 0x0A: "ReturniPodSoftwareVersion", 0x0B: "RequestiPodSerialNum",
    0x0C: "ReturniPodSerialNum", 0x0D: "RequestiPodModelNum", 0x0E: "ReturniPodModelNum",
    0x0F: "RequestLingoProtocolVersion", 0x10: "ReturnLingoProtocolVersion",
    0x11: "RequestTransportMaxPayloadSize", 0x12: "ReturnTransportMaxPayloadSize",
    0x13: "IdentifyDeviceLingoes", 0x14: "GetDevAuthenticationInfo", 0x15: "RetDevAuthenticationInfo",
    0x16: "AckDevAuthenticationInfo", 0x17: "GetDevAuthenticationSignature",
    0x18: "RetDevAuthenticationSignature", 0x19: "AckDevAuthenticationStatus",
    0x1A: "GetiPodAuthenticationInfo", 0x1B: "RetiPodAuthenticationInfo", 0x1C: "AckiPodAuthenticationInfo",
    0x1D: "GetiPodAuthenticationSignature", 0x1E: "RetiPodAuthenticationSignature",
    0x1F: "AckiPodAuthenticationStatus", 0x23: "NotifyiPodStateChange", 0x24: "GetiPodOptions",
    0x25: "RetiPodOptions", 0x27: "GetAccessoryInfo", 0x28: "RetAccessoryInfo", 0x29: "GetiPodPreferences",
    0x2A: "RetiPodPreferences", 0x2B: "SetiPodPreferences", 0x35: "GetUIMode", 0x36: "RetUIMode",
    0x37: "SetUIMode", 0x38: "StartIDPS", 0x39: "SetFIDTokenValues", 0x3A: "RetFIDTokenValueACKs",
    0x3B: "EndIDPS", 0x3C: "IDPSStatus", 0x3F: "OpenDataSessionForProtocol", 0x40: "CloseDataSession",
    0x41: "DevACK", 0x42: "DevDataTransfer", 0x43: "IPodDataTransfer", 0x46: "SetAccStatusNotification",
    0x47: "RetAccStatusNotification", 0x48: "AccessoryStatusNotification", 0x49: "SetEventNotification",
    0x4A: "IPodNotification", 0x4B: "GetiPodOptionsForLingo", 0x4C: "RetiPodOptionsForLingo",
    0x4D: "GetEventNotification", 0x4E: "RetEventNotification", 0x4F: "GetSupportedEventNotification",
    0x50: "CancelCommand", 0x51: "RetSupportedEventNotification", 0x54: "SetAvailableCurrent",
    0x64: "RequestApplicationLaunch", 0x65: "GetNowPlayingFocusApp", 0x66: "RetNowPlayingFocusApp",
}
LINGO = {0x00: "General", 0x02: "SimpleRemote", 0x03: "DisplayRemote", 0x04: "ExtRemote",
         0x0A: "DigitalAudio", 0x0C: "Storage"}
AUTH_IPOD = {0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F}

TRACE_RE = re.compile(r"^\s*(\d+)\s+([<>{}])((?:\s+[0-9A-Fa-f]{2})+)\s*$")


def parse_packets(frame):
    """Find packets 0x55 in the joined frame. Returns a list (payload or None on error)."""
    out = []
    i = 0
    while True:
        try:
            i = frame.index(0x55, i)
        except ValueError:
            return out
        p = frame[i + 1:]
        if len(p) < 3:
            out.append(None)
            return out
        if p[0] == 0x00:
            off, n = 3, (p[1] << 8) | p[2]
        else:
            off, n = 1, p[0]
        pkt = p[: off + n + 1]
        if len(pkt) < off + n + 1 or sum(pkt) & 0xFF != 0:
            out.append(None)
            return out
        out.append(bytes(p[off: off + n]))
        i += 1 + off + n + 1


def describe(payload):
    lingo = payload[0]
    if lingo == 0x04 and len(payload) >= 3:
        cmd = (payload[1] << 8) | payload[2]
        return f"{lingo:02X}:{cmd:04X} {LINGO.get(lingo, '?')}", payload[3:], lingo, cmd
    cmd = payload[1] if len(payload) > 1 else -1
    name = GENERAL.get(cmd, "?") if lingo == 0x00 else LINGO.get(lingo, "?")
    return f"{lingo:02X}:{cmd:02X} {name}", payload[2:], lingo, cmd


class SerialStream:
    """Serial iAP stream: returns a list of payloads (None — broken packet)."""
    def __init__(self):
        self.buf = bytearray()

    def add(self, data):
        self.buf += data
        out = []
        while True:
            i = self.buf.find(0x55)
            if i < 0:
                self.buf = bytearray()
                return out
            del self.buf[:i]
            if len(self.buf) < 2:
                return out
            if self.buf[1] == 0x00:
                if len(self.buf) < 4:
                    return out
                hdr, n = 4, (self.buf[2] << 8) | self.buf[3]
            else:
                hdr, n = 2, self.buf[1]
            total = hdr + n + 1
            if len(self.buf) < total:
                return out
            if sum(self.buf[1:total]) & 0xFF:
                out.append(None)
                del self.buf[:1]
                continue
            out.append(bytes(self.buf[hdr:hdr + n]))
            del self.buf[:total]


class Assembler:
    def __init__(self):
        self.buf = bytearray()

    def add(self, report):
        """report = [ID, link control, data ...]. Returns the frame when it is complete."""
        if len(report) < 2:
            return None
        lc, data = report[1], report[2:]
        if lc in (0x00, 0x02):
            self.buf = bytearray()
        elif lc not in (0x01, 0x03):
            return None
        self.buf += data
        if lc in (0x00, 0x01):
            frame, self.buf = bytes(self.buf), bytearray()
            return frame
        return None


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    trace_only = "--trace-only" in argv
    asm = {"<": Assembler(), ">": Assembler()}
    ser = {"{": SerialStream(), "}": SerialStream()}
    stats = {"rx": 0, "tx": 0, "bad": 0}
    seen = []
    with open(argv[1], "r", errors="replace") as f:
        for raw in f:
            line = raw.rstrip("\r\n")
            m = TRACE_RE.match(line)
            if not m:
                if not trace_only and line.strip():
                    print(f"   | {line}")
                continue
            t, d = int(m.group(1)), m.group(2)
            data = bytes(int(x, 16) for x in m.group(3).split())
            if d in "{}":
                payloads = ser[d].add(data)
                d = "<" if d == "{" else ">"
            else:
                frame = asm[d].add(data)
                if frame is None:
                    continue
                payloads = parse_packets(frame)
            who = "Radio iPod" if d == "<" else "iPod → Radio"
            for pl in payloads:
                if pl is None:
                    stats["bad"] += 1
                    print(f"{t / 1e6:10.3f}s {who}  Error: broken or incomplete packet")
                    continue
                stats["rx" if d == "<" else "tx"] += 1
                head, body, lingo, cmd = describe(pl)
                seen.append((d, lingo, cmd))
                flag = "<<< Authentication iPod" if lingo == 0 and cmd in AUTH_IPOD else ""
                hexb = " ".join(f"{b:02X}" for b in body[:24]) + (" …" if len(body) > 24 else "")
                print(f"{t / 1e6:10.3f}s {who}  {head}  [{len(body)}] {hexb}{flag}")

    print("\n==== Results ====")
    print(f"packets from radio: {stats['rx']}, from probe: {stats['tx']}, broken: {stats['bad']}")
    radio = [(l, c) for d, l, c in seen if d == "<"]
    asked = sorted({c for l, c in radio if l == 0 and c in (0x1A, 0x1D)})
    if asked:
        names = ", ".join(f"{c:02X} {GENERAL[c]}" for c in asked)
        print(f"Radio asked for iPod authentication: {names}")
    else:
        print("no iPod authentication requests (0x1A/0x1D) from the radio")
    other = sorted({l for l, c in radio if l != 0})
    if other:
        print("The radio addressed the groups:" + ", ".join(f"{l:02X} {LINGO.get(l, '?')}" for l in other))
    if radio:
        l, c = radio[-1]
        last = GENERAL.get(c, "?") if l == 0 else LINGO.get(l, "?")
        print(f"last radio command: {l:02X}:{c:02X} {last}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
