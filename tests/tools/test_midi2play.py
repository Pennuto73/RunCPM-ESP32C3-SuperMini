#!/usr/bin/env python3
"""Host test for tools/midi2play.py: MIDI files built here, converted, checked."""
import os
import sys
import tempfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import midi2play  # noqa: E402

fails = 0


def check(cond, what):
    global fails
    print(("PASS " if cond else "FAIL ") + what)
    if not cond:
        fails += 1


def vlq(n):
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.insert(0, 0x80 | (n & 0x7F))
        n >>= 7
    return bytes(out)


def smf(tracks, division=480):
    """tracks: lists of (delta, bytes) events; End of Track added"""
    data = b"MThd" + (6).to_bytes(4, "big") + (1).to_bytes(2, "big") + len(tracks).to_bytes(2, "big")
    data += division.to_bytes(2, "big")
    for evs in tracks:
        body = b"".join(vlq(d) + e for d, e in evs) + vlq(0) + b"\xff\x2f\x00"
        data += b"MTrk" + len(body).to_bytes(4, "big") + body
    path = tempfile.mktemp(suffix=".mid")
    with open(path, "wb") as f:
        f.write(data)
    return path


def notes(seq, ch=0, gap=0):
    """seq: (pitch or None, ticks); a rest is None. Note-on/off with a gap."""
    evs, wait = [], 0
    for p, t in seq:
        if p is None:
            wait += t
            continue
        evs.append((wait, bytes([0x90 | ch, p, 100])))
        evs.append((t - gap, bytes([0x80 | ch, p, 0])))
        wait = gap
    return evs


Q = 480
E4, F4, G4, D4, C4 = 64, 65, 67, 62, 60
# Beethoven, Ode to Joy (public domain), tempo 120 (500000 us per quarter)
ode = [(E4, Q), (E4, Q), (F4, Q), (G4, Q), (G4, Q), (F4, Q), (E4, Q), (D4, Q),
       (C4, Q), (C4, Q), (D4, Q), (E4, Q), (E4, Q * 3 // 2), (D4, Q // 2), (D4, Q * 2)]
tempo = [(0, b"\xff\x51\x03\x07\xa1\x20")]
path = smf([tempo, notes(ode)])
ch, counts, lines = midi2play.convert(path)
text = " ".join(lines)
check(ch == 0 and counts == {0: 15}, "Ode to Joy: channel 1, 15 notes")
check(text == "T120 O4 E4 E4 F4 G4 G4 F4 E4 D4 C4 C4 D4 E4 E4. D8 D2", "Ode to Joy: " + text)

# Chords: the highest note; rests split into lengths; drums (channel 10) left out
chord = [(0, b"\x91\x3c\x64"), (0, b"\x91\x40\x64"), (0, b"\x91\x43\x64"),  # C E G together
         (Q, b"\x81\x3c\x00"), (0, b"\x81\x40\x00"), (0, b"\x81\x43\x00"),
         (Q * 5 // 2, b"\x91\x48\x64"), (Q // 4, b"\x91\x48\x00")]            # rest 2.5 q, C5 1/16 (vel 0 off)
drums = [(0, b"\x99\x24\x64"), (Q, b"\x89\x24\x00")] * 20
path2 = smf([tempo, chord, drums])
ch, counts, lines = midi2play.convert(path2)
text = " ".join(lines)
check(ch == 1, "drums left out: channel 2 chosen")
check(text == "T120 O4 G4 R2 R8 O5 C16", "chord -> highest note, rest split, octave change: " + text)

# Running status (no status byte repeated), a tempo of 90, --transpose
run = [(0, b"\xff\x51\x03" + (666667).to_bytes(3, "big")), (0, b"\x90\x45\x64"), (Q, b"\x45\x00"), (0, b"\x47\x64"),
       (Q * 2, b"\x47\x00")]
path3 = smf([run])
ch, counts, lines = midi2play.convert(path3, transpose=-12)
check(" ".join(lines) == "T90 O3 A4 B2", "running status, tempo 90, transpose: " + " ".join(lines))

# Long pieces are cut into lines no wider than --width
path4 = smf([tempo, notes([(60 + (i % 12), Q // 2) for i in range(200)])])
ch, counts, lines = midi2play.convert(path4, width=40)
check(len(lines) > 5 and all(len(ln) <= 40 for ln in lines), "lines no wider than 40")

# Three voices (PLAY3.BAS): tags, exact lengths (a note of odd length = note +
# rest), triplets, the lowest note for a bass, a transpose per voice
mel = notes([(None, Q), (E4, Q + 10), (F4, Q - 10), (G4, Q // 3), (A4 := 69, Q // 3), (G4, Q // 3)], ch=0)
pad = [(0, b"\x91\x3c\x64"), (0, b"\x91\x43\x64"), (Q * 4, b"\x81\x3c\x00"), (0, b"\x81\x43\x00")]
bass = [(0, b"\x92\x24\x64"), (0, b"\x92\x30\x64"), (Q * 2, b"\x82\x24\x00"), (0, b"\x82\x30\x00")]
path5 = smf([tempo, mel, pad, bass])
counts, lines = midi2play.convert3(path5, [midi2play.parse_voice(v) for v in "1,2,3L+12".split(",")])
check([ln[:2] for ln in lines] == ["A:", "B:", "C:"], "three voices: one line each, tagged " + str(lines))
check(lines[0] == "A:T120 V14 R4 O4 E4 R192 F8. R32. R96 G12 A12 G12",
      "voice A: rest first, Q+10 ticks = E4 R192, Q-10 = F8. R32. R96, triplets: " + lines[0])
check(lines[1] == "B:T120 V11 O4 G1", "voice B: highest note of the chord: " + lines[1])
check(lines[2] == "C:T120 V13 O3 C2", "voice C: lowest note (MIDI 36), up an octave: " + lines[2])
check(midi2play.split_units(50) == ["4", "96"] and midi2play.split_units(1) == ["192"],
      "lengths in 1/192: 50 = 4 + 96")
check(midi2play.main(["--voices", "1,2", path5]) == 2 and midi2play.main(["--voices", "1,2,17", path5]) == 2
      and midi2play.main(["--voices", "1,2,3", "--volumes", "1,2,16", path5]) == 2,
      "--voices needs three channels 1-16, --volumes three numbers 0-15")
try:
    midi2play.convert3(path5, [midi2play.parse_voice(v) for v in "1,2,9".split(",")])
    check(False, "a voice on a channel without notes is refused")
except ValueError:
    check(True, "a voice on a channel without notes is refused")

# Not a MIDI file
bad = tempfile.mktemp()
with open(bad, "wb") as f:
    f.write(b"hello")
try:
    midi2play.convert(bad)
    check(False, "a non-MIDI file is refused")
except ValueError:
    check(True, "a non-MIDI file is refused")

for p in (path, path2, path3, path4, path5, bad):
    os.remove(p)
print("midi2play: %d failures" % fails)
sys.exit(1 if fails else 0)
