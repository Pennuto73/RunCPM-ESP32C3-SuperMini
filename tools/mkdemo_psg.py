#!/usr/bin/env python3
"""Builds tools/sd/A0/DEMO.PSG: Frere Jacques (traditional) as a canon on the three
YM2149 channels, with a software envelope per frame, as trackers do.

usage: mkdemo_psg.py DEMO.PSG
"""
import sys
CLK = 1789773
mel = [("C4",4),("D4",4),("E4",4),("C4",4)]*2 + [("E4",4),("F4",4),("G4",8)]*2 + \
      [("G4",2),("A4",2),("G4",2),("F4",2),("E4",4),("C4",4)]*2 + [("C4",4),("G3",4),("C4",8)]*2
NAMES = {"C":0,"D":2,"E":4,"F":5,"G":7,"A":9,"B":11}
def hz(n): return 440 * 2 ** ((12*(int(n[1])+1) + NAMES[n[0]] - 69) / 12)
EIGHTH = 12  # frames per eighth note (50 Hz)
def voice(start, oct_shift, reps=2):
    ev = []  # (frame, period or None, length)
    t = start
    for _ in range(reps):
        for n, l in mel:
            ev.append((t, round(CLK / 16 / (hz(n) * 2 ** oct_shift)), l * EIGHTH // 2))
            t += l * EIGHTH // 2
    return ev, t
vs = [voice(0, 0), voice(8 * 2 * EIGHTH, 0), voice(16 * 2 * EIGHTH, -1)]
total = max(t for _, t in vs) + 10
regs = {}
out = bytearray(b"PSG\x1a" + bytes([10, 50]) + bytes(10))
def w(r, v, frame_regs):
    if regs.get(r) != v or r == 13:
        frame_regs.append((r, v)); regs[r] = v
for f in range(total):
    fr = []
    if f == 0:
        w(7, 0xB8, fr)
    for c, (ev, _) in enumerate(vs):
        vol = 0
        for (t, p, l) in ev:
            if t <= f < t + l:
                w(2 * c, p & 0xFF, fr); w(2 * c + 1, p >> 8, fr)
                age = f - t
                vol = 0 if l - age <= 2 else max(14 - c - age // 3, 7 - c)
                break
        w(8 + c, vol, fr)
    for r, v in fr:
        out += bytes([r, v])
    out.append(0xFF)
out.append(0xFD)
open(sys.argv[1], "wb").write(out)
print(len(out), "bytes", total, "frames", total / 50, "s")
