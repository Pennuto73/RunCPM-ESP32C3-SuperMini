#!/usr/bin/env python3
"""Turns the output of ./preview into one PNG sheet (LCD-like colours)."""
import sys
from PIL import Image, ImageDraw

def scale(i):  # small LCDs enlarged 4x, the 240x240 ST7789 2x
    return 4 if i["w"] <= 128 else 2


def colours(i):  # (background, ink) of a reflective LCD
    return (166, 190, 150), (20, 30, 20)


def rgb565(v):
    return ((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31

imgs, cur = [], None
for line in sys.stdin.read().splitlines():
    if line.startswith("IMG ") or line.startswith("IMGC "):
        kind, w, h, label = line.split(" ", 3)
        cur = {"w": int(w), "h": int(h), "label": label, "rows": [], "rgb": kind == "IMGC"}
        imgs.append(cur)
    elif cur is not None and line:
        cur["rows"].append(line)

pad, label_h = 16, 18
width = max(i["w"] * scale(i) for i in imgs) + 2 * pad
height = sum(i["h"] * scale(i) + label_h + pad for i in imgs) + pad
sheet = Image.new("RGB", (width, height), (40, 40, 40))
draw = ImageDraw.Draw(sheet)
y = pad
for i in imgs:
    draw.text((pad, y), i["label"], fill=(230, 230, 230))
    y += label_h
    bg, ink = colours(i)
    lcd = Image.new("RGB", (i["w"], i["h"]), bg)
    px = lcd.load()
    for yy, row in enumerate(i["rows"]):
        if i["rgb"]:  # RGB565, 4 hex digits per pixel
            for xx in range(len(row) // 4):
                px[xx, yy] = rgb565(int(row[xx * 4:xx * 4 + 4], 16))
            continue
        for xx, c in enumerate(row):
            if c == "1":
                px[xx, yy] = ink
    sc = scale(i)
    sheet.paste(lcd.resize((i["w"] * sc, i["h"] * sc), Image.NEAREST), (pad, y))
    y += i["h"] * sc + pad
sheet.save(sys.argv[1])
