#!/usr/bin/env python3
"""Test file of 30 s to check the AAC bitrate ceiling: tools/test_audio/ceiling_test_30s.wav (+ .m4a via afconvert).

0–10 s white noise (channels independent), 10–20 s noise with clicks, 20–30 s dense set of sines. The files are not committed (tools/test_audio/ is in .gitignore).
    python3 tools/gen_ceiling_test.py && afconvert -f m4af -d alac tools/test_audio/ceiling_test_30s.wav tools/test_audio/ceiling_test_30s.m4a
"""
import math, os, random, struct, wave

random.seed(7)
sr = 44100
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "test_audio")
os.makedirs(out, exist_ok=True)


def clip(x):
    return int(max(-1, min(1, x)) * 32767)


fr = bytearray()
for i in range(sr * 30):
    t = i / sr
    if t < 10:
        l = (random.random() * 2 - 1) * 0.5
        r = (random.random() * 2 - 1) * 0.5
    elif t < 20:
        env = math.exp(-(t % 0.15) * 60)
        l = (random.random() * 2 - 1) * (0.1 + 0.5 * env)
        r = (random.random() * 2 - 1) * (0.1 + 0.5 * env)
    else:
        l = sum(math.sin(2 * math.pi * (f + f * 0.02 * math.sin(2 * math.pi * 0.5 * t)) * t) for f in (100, 230, 520, 1100, 2300, 4700, 7300, 10500, 13700, 16900)) * 0.045
        r = sum(math.sin(2 * math.pi * (f * 1.03 + f * 0.02 * math.cos(2 * math.pi * 0.7 * t)) * t + 1.3) for f in (140, 310, 690, 1500, 3100, 5900, 8800, 11900, 15200, 17900)) * 0.045
    fr += struct.pack("<hh", clip(l), clip(r))
w = wave.open(os.path.join(out, "ceiling_test_30s.wav"), "wb")
w.setnchannels(2)
w.setsampwidth(2)
w.setframerate(sr)
w.writeframes(bytes(fr))
w.close()
