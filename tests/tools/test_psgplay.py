#!/usr/bin/env python3
"""Host test for tools/psgplay (the Linux .PSG player): builds it, renders
DEMO.PSG and generated files to WAV, checks length, pitch and errors.

usage: test_psgplay.py <repo dir> <work dir>
"""
import os
import struct
import subprocess
import sys
import wave

repo, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
fails = 0


def check(cond, what):
    global fails
    print(("PASS " if cond else "FAIL ") + what)
    if not cond:
        fails += 1


exe = os.path.join(work, "psgplay")
r = subprocess.run(["g++", "-O2", "-Wall", "-Wextra", "-Werror", "-o", exe,
                    os.path.join(repo, "tools", "psgplay", "psgplay.cpp")], capture_output=True, text=True)
check(r.returncode == 0, "psgplay builds without warnings " + r.stderr[-300:])


def render(psg, rate=44100):
    out = os.path.join(work, "t.wav")
    r = subprocess.run([exe, "-r", str(rate), "-o", out, psg], capture_output=True, text=True)
    w = wave.open(out)
    n = w.getnframes()
    d = struct.unpack("<%dh" % n, w.readframes(n))
    return r, w.getframerate(), d


def hz(d, rate, t0, t1):
    seg = d[int(t0 * rate):int(t1 * rate)]
    return sum(1 for a, b in zip(seg, seg[1:]) if a < 0 <= b) / (t1 - t0)


r, rate, d = render(os.path.join(repo, "tools", "sd", "A0", "DEMO.PSG"))
check(r.returncode == 0 and "end, 0:38" in r.stderr and abs(len(d) / rate - 38.62) < 0.02,
      "DEMO.PSG: 38.6 s (%.2f s)" % (len(d) / rate))
check(abs(hz(d, rate, 0.05, 0.40) - 262) < 4 and abs(hz(d, rate, 0.53, 0.88) - 294) < 4,
      "DEMO.PSG: first notes C4 and D4 at their pitch")
check(max(map(abs, d)) < 32767, "no clipping")

# 60 Hz header, 120 frames of A4 (period 254) on channel A: 2 s, 440 Hz
psg = os.path.join(work, "t60.psg")
with open(psg, "wb") as f:
    f.write(b"PSG\x1a" + bytes([10, 60]) + bytes(10) + bytes([0, 254, 1, 0, 7, 0xBE, 8, 15]) + b"\xff" * 119 + b"\xfd")
r, rate, d = render(psg, 22050)
check(rate == 22050 and abs(len(d) / rate - 2.0) < 0.02 and abs(hz(d, rate, 0.2, 1.8) - 440) < 4,
      "60 Hz frames, 22050 samples/s: 2 s of 440 Hz (%.2f s, %.0f Hz)" % (len(d) / rate, hz(d, rate, 0.2, 1.8)))
with open(psg, "wb") as f:
    f.write(b"YM5!" + bytes(20))
r = subprocess.run([exe, "-o", os.path.join(work, "x.wav"), psg], capture_output=True, text=True)
check(r.returncode == 1 and "not a PSG file" in r.stderr, "other files refused")
r = subprocess.run([exe], capture_output=True, text=True)
check(r.returncode == 2 and "usage" in r.stderr, "usage")
print("psgplay: %d failures" % fails)
sys.exit(1 if fails else 0)
