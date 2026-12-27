#!/usr/bin/env python3
"""Speaker ports (sound_core.h) through the posix RunCPM build.

usage: run_sound.py <RunCPM binary built with SOUND=1> <sd folder>

Assembles BEEP.Z80 with Z80ASM, runs BEEP with and without arguments and
MELODY.BAS, PLAY.BAS and PSGDEMO.BAS in MBASIC; the notes are read back from the log the posix build
writes to RUNCPM_SOUND_LOG ("<Hz> <1/100 s>" per line).
"""
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from run_session import Session, check  # noqa: E402


def main():
    binary, sd = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    log = os.path.join(tempfile.mkdtemp(), "sound.log")
    os.environ["RUNCPM_SOUND_LOG"] = log

    def notes():
        if not os.path.exists(log):
            return []
        with open(log) as f:
            lines = [ln.strip() for ln in f if ln.strip()]
        os.remove(log)
        return lines

    s = Session(binary, sd)
    try:
        s.read_until("A0>")
        s.send("ERA BEEP.COM\r")
        s.read_until("A0>")
        s.send("Z80ASM BEEP/F\r")
        out = s.read_until("A0>", timeout=60)
        check(" 0 Error(s)" in out, "Z80ASM assembles BEEP.Z80")
        notes()
        s.send("BEEP\r")
        s.read_until("A0>")
        check(notes() == ["1000 10"], "BEEP: 1000 Hz for 0.1 s")
        s.send("BEEP 440 50\r")
        s.read_until("A0>")
        check(notes() == ["440 50"], "BEEP 440 50")
        s.send("BEEP 440\r")
        s.read_until("A0>")
        check(notes() == ["440 10"], "BEEP 440: default duration")
        s.send("BEEP 330 600\r")
        s.read_until("A0>")
        check(notes() == ["330 255", "330 255", "330 90"], "BEEP 330 600: long note in pieces of 255")
        s.send("BEEP 0 20\r")
        s.read_until("A0>")
        check(notes() == ["0 20"], "BEEP 0 20: a pause")
        s.send("BEEP 70000\r")
        out = s.read_until("A0>")
        check("BEEP [Hz" in out and notes() == [], "BEEP 70000: usage, nothing played")
        s.send("BEEP 4X0\r")
        out = s.read_until("A0>")
        check("BEEP [Hz" in out and notes() == [], "BEEP 4X0: usage")
        s.send("BEEP 440 50 64\r")
        s.read_until("A0>")
        check(notes() == ["volume 64", "440 50"], "BEEP 440 50 64: volume, then the note")
        s.send("BEEP 440 50 300\r")
        out = s.read_until("A0>")
        check("BEEP [Hz" in out and notes() == [], "BEEP with volume 300: usage")
        s.send("BEEP 440 50 9 1\r")
        out = s.read_until("A0>")
        check("BEEP [Hz" in out and notes() == [], "BEEP with four numbers: usage, nothing changed")
        s.send("BEEP 440 50 255\r")
        s.read_until("A0>")
        check(notes() == ["volume 255", "440 50"], "BEEP volume back to 255")
        s.send("MBASIC MELODY\r")
        out = s.read_until("Ok", timeout=60)
        check("Frere Jacques" in out, "MELODY.BAS runs in MBASIC")
        n = notes()
        check(len(n) == 64 and n[0] == "262 27" and n[1] == "0 3" and n[-2] == "262 57",
              "MELODY.BAS: 32 notes, each with a short gap (%d lines)" % len(n))
        s.send("SYSTEM\r")
        s.read_until("A0>")
        # PLAY.BAS: music strings, the built-in example (Ode to Joy)
        s.send("MBASIC PLAY\r")
        s.read_until("example)?", timeout=30)
        s.send("\r")
        out = s.read_until("Ok", timeout=60)
        n = notes()
        check("End" in out and len(n) == 60 and n[0] == "330 47" and n[1] == "0 3" and n[-2] == "262 97",
              "PLAY.BAS: the example, 30 notes with the right pitch and length (%d lines)" % len(n))
        # a music file: octaves, volume, rests, sharp and flat
        with open(os.path.join(sd, "A", "0", "SCALE.TXT"), "w", newline="") as f:
            f.write("T240 O4 L8 C D E F G A B >C\r\nV64 <C4 R4 C#4 D-4 P8 c8\r\n")
        s.send("RUN\r")
        s.read_until("example)?", timeout=30)
        s.send("SCALE.TXT\r")
        s.read_until("Ok", timeout=60)
        n = notes()
        check(n[0:16:2] == ["262 10", "294 10", "330 10", "349 10", "392 10", "440 10", "494 10", "523 10"],
              "PLAY.BAS: a scale from a file, > up an octave")
        check(n[16:] == ["volume 64", "262 22", "0 3", "0 25", "277 22", "0 3", "277 22", "0 3", "0 13", "262 10", "0 3"],
              "PLAY.BAS: volume, rests, C# = D-, lower case")
        os.remove(os.path.join(sd, "A", "0", "SCALE.TXT"))
        s.send("SYSTEM\r")
        s.read_until("A0>")
        # PSGDEMO.BAS: the YM2149 registers, then a canon on the queues of voices 1-3
        s.send("MBASIC PSGDEMO\r")
        out = s.read_until("Ok", timeout=120)
        n = notes()
        psg = [x for x in n if x.startswith("psg ")]
        check("End" in out and "psg 0 171" in psg and "psg 1 1" in psg and "psg 7 184" in psg
              and "psg 13 14" in psg and "psg 6 31" in psg,
              "PSGDEMO.BAS: chord, envelopes and noise on the PSG registers (%d writes)" % len(psg))
        v = [x for x in n if x.startswith("v")]
        check([x for x in v if x.startswith("v1 ") and "volume" not in x][:2] == ["v1 262 30 16", "v1 294 30 16"]
              and v.count("v2 0 240 16") == 1 and v.count("v3 0 240 16") == 2
              and len([x for x in v if x.split()[1] != "volume"]) == 99
              and "v1 volume 16" in v,
              "PSGDEMO.BAS: canon, 32 notes on each voice, B and C two and four bars later (%d lines)" % len(v))
        check(n.index("v1 262 30 16") < n.index("v3 0 240 16"), "PSGDEMO.BAS: voices queued in order")
        s.send("SYSTEM\r")
        s.read_until("A0>")
        # PLAY3.BAS: three voices; the example (a canon), then a file
        s.send("MBASIC PLAY3\r")
        s.read_until("example)?", timeout=30)
        s.send("\r")
        out = s.read_until("Ok", timeout=120)
        n = notes()

        def totals(lines):
            t = {1: 0, 2: 0, 3: 0}
            for x in lines:
                f = x.split()
                if len(f) == 4 and f[0] in ("v1", "v2", "v3") and f[1] != "volume":
                    t[int(f[0][1])] += int(f[2])
            return t
        t = totals(n)
        check("End" in out and n[n.index("v1 volume 13") + 1] == "v1 262 57 13" and "v2 0 240 11" in n
              and t[2] == t[1] + 480 and t[3] == t[1] + 960,
              "PLAY3.BAS: the canon, B and C two and four bars later (%s)" % t)
        with open(os.path.join(sd, "A", "0", "THREE.TXT"), "w", newline="") as f:
            f.write("A:T120 V10 L4 C D E F\r\nB:T120 O3 L2 C G\r\nc:t120 o2 l1 c\r\nA:S8 M300 G2 R8 V15 a8\r\n"
                    "C:L12 C C C R2 F+16 G-16 R8\r\nB:R1\r\nA4\r\n")
        s.send("RUN\r")
        s.read_until("example)?", timeout=30)
        s.send("THREE.TXT\r")
        out = s.read_until("Ok", timeout=120)
        n = notes()
        t = totals(n)
        check("End" in out and t[1] == t[2] == t[3] == 400, "PLAY3.BAS: three voices of the same length end together (%s)" % t)
        check(n[n.index("v1 volume 10") + 1] == "v1 262 47 10" and "v2 131 97 12" in n and "v3 65 197 12" in n,
              "PLAY3.BAS: tags in either case, octaves, lengths per voice")
        check("psg 13 8" in n and "v1 volume 16" in n and "psg 11 44" in n and "psg 12 1" in n
              and "v1 392 97 16" in n and "v1 440 22 15" in n and "v1 440 47 15" in n,
              "PLAY3.BAS: S (envelope shape), M (period), V back to a fixed volume, an untagged line on A")
        check(n.count("v3 65 14 12") == 2 and "v3 65 13 12" in n and "v3 92 10 12" in n and "v3 92 9 12" in n,
              "PLAY3.BAS: triplets (1/12) and sixteenths on the exact running time, F+ = G-")
        os.remove(os.path.join(sd, "A", "0", "THREE.TXT"))
        s.send("SYSTEM\r")
        s.read_until("A0>")
        # PSGPLAY: .PSG register logs, timed by voice-0 pauses of one frame
        s.send("ERA PSGPLAY.COM\r")
        s.read_until("A0>")
        s.send("Z80ASM PSGPLAY/F\r")
        out = s.read_until("A0>", timeout=60)
        check(" 0 Error(s)" in out, "Z80ASM assembles PSGPLAY.Z80")

        def psgfile(name, data, rate=50, version=10, magic=b"PSG\x1a"):
            with open(os.path.join(sd, "A", "0", name), "wb") as f:
                f.write(magic + bytes([version, rate]) + bytes(10) + data)

        song = bytes([0, 0xFE, 1, 0, 7, 0xBE, 8, 15, 0xFF, 0, 0x80, 0xFF, 0xFE, 2, 8, 0, 0xFD, 8, 9])
        psgfile("T1.PSG", song)
        notes()
        s.send("PSGPLAY T1\r")
        out = s.read_until("A0>", timeout=30)
        n = notes()
        psg = [x for x in n if x.startswith("psg ")]
        check("Playing at 50 Hz" in out and "End, 0:00" in out, "PSGPLAY T1: default extension .PSG, 50 Hz, the end")
        check(psg == ["psg 0 254", "psg 1 0", "psg 7 190", "psg 8 15", "psg 0 128", "psg 8 0", "psg 8 0", "psg 9 0",
                      "psg 10 0"],
              "PSGPLAY: register writes in order, FDh ends, then silence (%s)" % psg)
        check(n.count("0 2") == 12 and n[-1] == "stop" or (n.count("0 2") == 12 and "stop" in n),
              "PSGPLAY: one 2/100 s pause per frame: 1 + 2 frame ends + FEh 2 = 8 (%d)" % n.count("0 2"))
        # 60 Hz: pauses of 1, 2, 2 hundredths; a long file across many 128-byte records
        long = bytearray()
        for i in range(300):
            long += bytes([0, i & 0xFF, 0xFF])
        psgfile("T2.PSG", bytes(long), rate=60)
        s.send("PSGPLAY T2.PSG\r")
        out = s.read_until("A0>", timeout=60)
        n = notes()
        psg = [x for x in n if x.startswith("psg 0 ")]
        pauses = [x for x in n if x in ("0 1", "0 2")]
        check("Playing at 60 Hz" in out and len(psg) == 300 and psg[255] == "psg 0 255" and psg[299] == "psg 0 43",
              "PSGPLAY T2: 300 frames over 8 records, every write read (%d)" % len(psg))
        check(len(pauses) == 302 and sum(int(x.split()[1]) for x in pauses) == 503 and "End, 0:05" in out,
              "PSGPLAY: 60 Hz exact over time (1, 2, 2 hundredths: 302 pauses, 503/100 s)")
        psgfile("T3.PSG", b"\xff", version=0, rate=60)
        s.send("PSGPLAY T3\r")
        out = s.read_until("A0>", timeout=30)
        check("Playing at 50 Hz" in out, "PSGPLAY: version 0 header: 50 Hz")
        psgfile("T4.PSG", b"", magic=b"YM5!")
        s.send("PSGPLAY T4\r")
        out = s.read_until("A0>", timeout=30)
        check("Not a PSG file" in out, "PSGPLAY: other files refused")
        notes()
        s.send("PSGPLAY DEMO\r")
        out = s.read_until("A0>", timeout=60)
        n = notes()
        check("End, 0:38" in out and len([x for x in n if x.startswith("psg ")]) == 1774,
              "PSGPLAY DEMO: the demo on the SD, 38 s, 1774 register writes")
        s.send("PSGPLAY NOFILE\r")
        out = s.read_until("A0>", timeout=30)
        check("File not found" in out, "PSGPLAY: no such file")
        s.send("PSGPLAY\r")
        out = s.read_until("A0>", timeout=30)
        check("Use: PSGPLAY" in out, "PSGPLAY: usage")
        for t in ("T1", "T2", "T3", "T4"):
            os.remove(os.path.join(sd, "A", "0", t + ".PSG"))
        notes()
        s.send("EXIT\r")
        s.wait_exit()
    except Exception as e:
        print(s.log.decode(errors="replace")[-3000:])
        print("FAIL", e)
        sys.exit(1)
    print("speaker session OK")


if __name__ == "__main__":
    main()
