#!/usr/bin/env python3
"""Converts a standard MIDI file (.mid) into music strings for PLAY.BAS (one
voice) or PLAY3.BAS (three voices).

usage: midi2play.py [options] file.mid [output.txt]

The speaker plays one note at a time, so one melody line is taken: one
channel (by default the one with the most notes, drums excluded), and when
several notes sound together the highest one. Note lengths are rounded to
the nearest length PLAY knows (whole to 1/64, with or without a dot);
longer rests are split. The tempo is the file's (T, quarters per minute).

Three voices (PLAY3.BAS, the emulated YM2149): --voices A,B,C takes one
MIDI channel for each voice; after a channel number, L = the lowest note
instead of the highest (for a bass), +N / -N = transpose that voice (e.g.
--voices 16,11,7L+12). Each output line starts with A:, B: or C:. The
lengths are exact (a grid of 1/192 of a whole note, notes followed by
rests where needed), so the three voices stay together to the end.

options:
  --list            show the channels with their notes, then stop
  --voices A,B,C    three voices for PLAY3.BAS (see above)
  --volumes a,b,c   their volumes 0-15 (default 14,11,13)
  --channel N       take MIDI channel N (1-16)
  --transpose N     move every note by N semitones (e.g. -12 = an octave down)
  --tempo T         set the tempo instead of the file's
  --width N         characters per output line (default 70)

The output (a text file, or the screen without output.txt) goes on the SD
card: MBASIC PLAY, then its name. No other module is needed (Python 3).
"""
import sys

NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def varlen(data, i):
    v = 0
    while True:
        b = data[i]
        i += 1
        v = (v << 7) | (b & 0x7F)
        if not b & 0x80:
            return v, i


def read_midi(path):
    """-> (ticks per quarter, notes [(start, end, channel, pitch)], tempos [(tick, us per quarter)])"""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"MThd":
        raise ValueError("not a MIDI file (no MThd)")
    hlen = int.from_bytes(data[4:8], "big")
    ntracks = int.from_bytes(data[10:12], "big")
    division = int.from_bytes(data[12:14], "big")
    if division & 0x8000:
        raise ValueError("SMPTE time division not supported")
    pos = 8 + hlen
    notes, tempos = [], []
    for _ in range(ntracks):
        if data[pos:pos + 4] != b"MTrk":
            raise ValueError("bad track header")
        tlen = int.from_bytes(data[pos + 4:pos + 8], "big")
        i, end = pos + 8, pos + 8 + tlen
        pos = end
        tick, status = 0, 0
        playing = {}  # (channel, pitch) -> start
        while i < end:
            delta, i = varlen(data, i)
            tick += delta
            b = data[i]
            if b & 0x80:
                status = b
                i += 1
            if status == 0xFF:  # meta
                mtype = data[i]
                mlen, i = varlen(data, i + 1)
                if mtype == 0x51 and mlen == 3:
                    tempos.append((tick, int.from_bytes(data[i:i + 3], "big")))
                i += mlen
                if mtype == 0x2F:
                    break
                continue
            if status in (0xF0, 0xF7):  # sysex
                slen, i = varlen(data, i)
                i += slen
                continue
            kind, ch = status & 0xF0, status & 0x0F
            if kind in (0xC0, 0xD0):
                i += 1
                continue
            a, v = data[i], data[i + 1]
            i += 2
            if kind == 0x90 and v > 0:
                key = (ch, a)
                if key in playing:  # the same note again: end the first
                    notes.append((playing[key], tick, ch, a))
                playing[key] = tick
            elif kind == 0x80 or (kind == 0x90 and v == 0):
                key = (ch, a)
                if key in playing:
                    notes.append((playing.pop(key), tick, ch, a))
        for (ch, a), start in playing.items():
            notes.append((start, tick, ch, a))
    return division, notes, tempos


def melody(notes, channel, low=False):
    """One line: the highest (low: the lowest) note sounding at each moment -> [(start, end, pitch)]"""
    ns = [(s, e, p) for s, e, c, p in notes if c == channel and e > s]
    points = sorted({t for s, e, _ in ns for t in (s, e)})
    out = []
    for a, b in zip(points, points[1:]):
        sounding = [p for s, e, p in ns if s <= a and e >= b]
        if not sounding:
            continue
        p = min(sounding) if low else max(sounding)
        # a new note starts here if that one begins at a
        starts = any(s == a and q == p for s, _, q in ns)
        if out and out[-1][2] == p and out[-1][1] == a and not starts:
            out[-1] = (out[-1][0], b, p)
        else:
            out.append((a, b, p))
    return out


LENGTHS = []
for n in (1, 2, 4, 8, 16, 32, 64):
    LENGTHS.append((4.0 / n, str(n)))
    LENGTHS.append((6.0 / n, "%d." % n))
LENGTHS.sort(reverse=True)


def nearest(quarters):
    return min(LENGTHS, key=lambda x: abs(x[0] - quarters))


def rests(quarters):
    """a rest as a sum of lengths (greedy), the rounding error below 1/64"""
    out = []
    while quarters > 1.0 / 32:
        q, name = next(((q, nm) for q, nm in LENGTHS if q <= quarters + 1e-9), LENGTHS[-1])
        out.append(name)
        quarters -= q
    return out


def convert(path, channel=None, transpose=0, tempo=None, width=70):
    division, notes, tempos = read_midi(path)
    counts = {}
    for _, _, c, _ in notes:
        counts[c] = counts.get(c, 0) + 1
    if channel is None:
        cands = [c for c in counts if c != 9] or list(counts)
        if not cands:
            raise ValueError("no notes in the file")
        channel = max(cands, key=lambda c: counts[c])
    line = melody(notes, channel)
    if tempo is None:
        us = tempos[0][1] if tempos else 500000
        tempo = max(32, min(255, round(60000000 / us)))
    tokens = ["T%d" % tempo]
    octave = None
    now = line[0][0] if line else 0
    for start, end, pitch in line:
        if start > now:
            tokens += ["R" + r for r in rests((start - now) / division)]
        p = pitch + transpose
        o, s = p // 12 - 1, p % 12
        if o < 0 or o > 8:
            raise ValueError("note out of range after --transpose: MIDI %d" % p)
        if o != octave:
            tokens.append("O%d" % o)
            octave = o
        tokens.append(NAMES[s] + nearest((end - start) / division)[1])
        now = end
    lines, cur = [], ""
    for t in tokens:
        if cur and len(cur) + 1 + len(t) > width:
            lines.append(cur)
            cur = t
        else:
            cur = cur + " " + t if cur else t
    if cur:
        lines.append(cur)
    return channel, counts, lines


# Three voices: lengths on a grid of 1/192 of a whole note (a quarter = 48),
# each written as one PLAY length or a sum of them, nothing rounded away.
UNIT_TOKENS = {}
for n in (1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 192):
    UNIT_TOKENS.setdefault(192 // n, str(n))
for n in (1, 2, 4, 8, 16, 32):
    UNIT_TOKENS.setdefault(288 // n, "%d." % n)
UNIT_SIZES = sorted(UNIT_TOKENS, reverse=True)


def split_units(u):
    """u units as a list of lengths (largest first)"""
    out = []
    while u > 0:
        size = next(x for x in UNIT_SIZES if x <= u)
        out.append(UNIT_TOKENS[size])
        u -= size
    return out


def parse_voice(spec):
    """'7L+12' -> (channel 6, low True, transpose 12)"""
    orig = spec
    spec = spec.strip().upper()
    num = ""
    while spec and spec[0].isdigit():
        num += spec[0]
        spec = spec[1:]
    if not num or not 1 <= int(num) <= 16:
        raise ValueError("bad voice %r: a MIDI channel 1-16 first" % orig)
    low = spec.startswith("L")
    if low:
        spec = spec[1:]
    return int(num) - 1, low, int(spec) if spec else 0


def convert3(path, voices, volumes=(14, 11, 13), transpose=0, tempo=None, width=70):
    """-> (counts, lines): lines tagged A: B: C: for PLAY3.BAS"""
    division, notes, tempos = read_midi(path)
    counts = {}
    for _, _, c, _ in notes:
        counts[c] = counts.get(c, 0) + 1
    if tempo is None:
        us = tempos[0][1] if tempos else 500000
        tempo = max(32, min(255, round(60000000 / us)))
    first = min((s for s, _, c, _ in notes if c in [v[0] for v in voices]), default=0)
    lines = []
    for tag, (channel, low, tr), vol in zip("ABC", voices, volumes):
        if channel not in counts:
            raise ValueError("channel %d has no notes" % (channel + 1))
        tokens = ["T%d" % tempo, "V%d" % vol]
        octave, now = None, 0

        def units(t):
            return round((t - first) * 48 / division)

        for start, end, pitch in melody(notes, channel, low):
            a, b = max(units(start), now), units(end)
            if b <= a:
                continue
            if a > now:
                tokens += ["R" + x for x in split_units(a - now)]
            p = pitch + transpose + tr
            o, n = p // 12 - 1, p % 12
            if o < 0 or o > 8:
                raise ValueError("note out of range after transposing: MIDI %d" % p)
            if o != octave:
                tokens.append("O%d" % o)
                octave = o
            parts = split_units(b - a)
            tokens.append(NAMES[n] + parts[0])
            tokens += ["R" + x for x in parts[1:]]
            now = b
        cur = ""
        for t in tokens:
            if cur and len(cur) + 1 + len(t) > width - 2:
                lines.append(tag + ":" + cur)
                cur = t
            else:
                cur = cur + " " + t if cur else t
        if cur:
            lines.append(tag + ":" + cur)
    return counts, lines


def main(argv):
    opts = {"channel": None, "transpose": 0, "tempo": None, "width": 70}
    files, listing, i = [], False, 0
    voices, volumes = None, (14, 11, 13)
    while i < len(argv):
        a = argv[i]
        if a == "--list":
            listing = True
        elif a in ("--voices", "--volumes") and i + 1 < len(argv):
            try:
                if a == "--voices":
                    voices = [parse_voice(x) for x in argv[i + 1].split(",")]
                    if len(voices) != 3:
                        raise ValueError("--voices needs three channels")
                else:
                    volumes = tuple(int(x) for x in argv[i + 1].split(","))
                    if len(volumes) != 3 or not all(0 <= v <= 15 for v in volumes):
                        raise ValueError("--volumes needs three numbers 0-15")
            except ValueError as e:
                print("midi2play: %s" % e, file=sys.stderr)
                return 2
            i += 1
        elif a in ("--channel", "--transpose", "--tempo", "--width") and i + 1 < len(argv):
            v = int(argv[i + 1])
            opts[a[2:]] = v - 1 if a == "--channel" else v
            i += 1
        elif a.startswith("--"):
            print(__doc__)
            return 2
        else:
            files.append(a)
        i += 1
    if not files:
        print(__doc__)
        return 2
    try:
        if voices and not listing:
            counts, lines = convert3(files[0], voices, volumes, opts["transpose"], opts["tempo"], opts["width"])
            ch = None
        else:
            ch, counts, lines = convert(files[0], **opts)
    except (ValueError, IndexError, OSError) as e:
        print("midi2play: %s" % e, file=sys.stderr)
        return 1
    if listing:
        for c in sorted(counts):
            print("channel %2d: %5d notes%s" % (c + 1, counts[c], "  (drums)" if c == 9 else ""))
        return 0
    text = "\r\n".join(lines) + "\r\n"  # CP/M line ends
    if len(files) > 1:
        with open(files[1], "w", newline="") as f:
            f.write(text)
        what = "three voices" if ch is None else "channel %d" % (ch + 1)
        print("%s, %d lines -> %s" % (what, len(lines), files[1]), file=sys.stderr)
    else:
        sys.stdout.write(text.replace("\r\n", "\n"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
