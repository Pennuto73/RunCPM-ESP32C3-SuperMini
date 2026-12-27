# Phase 2 – Display

Goal: the CP/M screen appears on the display. The top-left corner of the
display is cell (0,0) of the 80x24 virtual screen (`vterm`). The display
follows the output in real time. Then rotation and fonts are tried.

**Outside this phase:** joystick (phase 3) and overview (phase 4). During the
tests **do not touch the lever**: it moves the window. If it happens, restart
the board and the window goes back to (0,0). Move on to phase 3 only after
confirmation.

## 1. `#define`s to check or set

### `wifi_secrets.h` and `network_config.h`

As in phase 1, no change.

### `RunCPM/hardware/esp32/esp32_c3_supermini.h` (in the zip, ready for the Nokia 5110)

| `#define` | Value for phase 2 |
|---|---|
| `DISPLAY_CONSOLE` | **on** (commented out in phase 1) |
| `DISPLAY_TYPE_12864`, `DISPLAY_TYPE_ST7789` | both commented out → Nokia 5110. For another display remove the `//` from **one** of the two lines |
| `DISPLAY_ROTATE_*` | none on (0°): on the PCB the Nokia reads the right way up like this (checked; the first zip had `_180` by mistake) |
| `CONSOLE_FONT_SMALL` | on (4x6) |
| `DISPLAY_5110_CONTRAST` | commented out → U8g2 default contrast; if the text is too light or dark, enable it and try 100–180 |
| `DISPLAY_12864_DRIVER`, `DISPLAY_12864_CONTRAST` | 128x64 only: driver `…ERC12864_ALT…`, contrast 40 |
| `DISPLAY_ST7789_SCALE_2`, `…_SPI_MHZ 27`, `…_FG` green, `…_BG` black, `…_INVERT` | ST7789 only |
| `JOY_*` | do not change (phase 3) |

### Arduino IDE

The **U8g2 library by olikraus** is also needed (Library Manager; 2.36.19
tried here), for the ST7789 too.

Build here (core 4.0.0), no new warnings:

| Display | Flash |
|---|---|
| Nokia 5110 | 1 243 127 bytes (94%) |
| 128x64 | 1 243 991 bytes (94%) |
| ST7789 | 1 243 693 bytes (94%) |

## 2. What must appear on the serial port

About half a second after start-up a line like this appears:

```
Display: PCD8544 84x48, logical 84x48, font 4x6, view 21x8, joystick centre 2051/2039
```

`view` is the window in cells (columns x rows). Expected values with
`CONSOLE_FONT_SMALL`:

| Display | `Display:` | `view` |
|---|---|---|
| Nokia 5110 | `PCD8544 84x48, logical 84x48` | 21x8 |
| 128x64 | `128x64, logical 128x64` | 32x10 |
| ST7789, `SCALE_2` | `ST7789 240x240, logical 120x120` | 30x20 |

The `joystick centre` values must be between 1000 and 3500. The exact value
matters in phase 3.

## 3. Tests

Tests 1–5 are done with the zip's configuration. The display shows a window
of `view` columns and rows of the 80x24 screen.

**Changed after the first flash (user request):** with
`DISPLAY_FOLLOW_CURSOR` the window **follows the cursor** from boot, with the
cursor on the window's last row, like a terminal. The lever stops that and the
window stays where you take it; each press of the button switches between the
chosen position and the cursor (README §13). Tests 2 and 3 still apply: they
end with the cursor at the top left, so the window goes back to (0,0).

0. **Window following the cursor.** After start-up, without touching the
   joystick, the `A>` prompt must be on the display's last row and stay there
   with `DIR` and with MBASIC's count. Move the joystick: the serial port
   shows `Display: joystick used, the window no longer follows the cursor`
   and from then on the window stays where you take it. Then the **button**
   (short or long press is the same, it acts at once):
   - press → the window goes back to the prompt and follows it (`Display:
     button, the window follows the cursor`);
   - press → it goes back where you left it (`… is back where you left it`);
   - press → on the prompt again.

   Do not hold the button while powering the board (GPIO2).
1. **Start-up.** Power on without a telnet client. The RunCPM start messages
   appear on the display, from the top-left corner, before connecting with
   telnet.
2. **Corner (0,0).** Connect with telnet, start `MBASIC` and type:
   ```
   PRINT CHR$(27);"[2J";CHR$(27);"[H";"ABC"
   ```
   The screen clears. `A` must be in the **first** cell at the top left: no
   empty column or row before it, no pixel cut off above or to the left.
3. **Opposite corner of the window.** Still in MBASIC, with rows and columns
   equal to `view`. For the Nokia 5110 (21x8):
   ```
   PRINT CHR$(27);"[2J";CHR$(27);"[8;21H";"Z";CHR$(27);"[1;1H";
   ```
   `Z` must be **whole** in the last cell at the bottom right. With `[8;22H`
   or `[9;21H` instead it must not show: it is outside the window. For the
   other displays: 128x64 → `[10;32H`; ST7789 SCALE_2 → `[20;30H`.
4. **Real time.** Check these three behaviours:
   - `DIR` and `TYPE` of a long file: the display changes together with the
     terminal.
   - `FOR I=1 TO 3000:PRINT I:NEXT`: while it scrolls, the numbers of the
     first rows change. The display redraws at most 20 times a second, so with
     fast output it skips steps: that is normal. At the end it must show
     **exactly** the same first rows as the terminal on the PC.
   - With the screen still, the cursor blinks every half second, if it is
     inside the window (after test 2 it is).
5. **The display does not slow the rest down.** Run `BENCH` and compare with
   phase 1 (update 5: CPU 12.48 MHz, console 29 739 B/s, disk 234 KB/s read
   and 100 KB/s write). **`Disk data: read back correctly`** must appear. The
   SD card and the display share the SPI bus, so this line proves they do not
   disturb each other. Also copy a large file with `PIP` while the display
   updates.
6. **Rotation.** Rebuild with `DISPLAY_ROTATE_180` on: the page must come out
   upside down compared with before. Repeat test 2 in the position where the
   display reads the right way up. Put the right value back.
   - With the ST7789 only, `DISPLAY_ROTATE_90` and `_270` are tried too.
   - With the Nokia or 128x64, `_90` or `_270` must give a **compile error**
     (`need a square display`).
7. **Fonts.** Try the four fonts, one at a time, and note the `view` in the
   log and how readable it is. Repeat test 3 with the new `view`. Expected
   values:

   | Font | Cell | Nokia | 128x64 | ST7789 SCALE_2 |
   |---|---|---|---|---|
   | `TINY` | 4x6 | 21x8 | 32x10 | 30x20 |
   | `SMALL` | 4x6 | 21x8 | 32x10 | 30x20 |
   | `MEDIUM` | 5x8 | 16x6 | 25x8 | 24x15 |
   | `LARGE` | 6x10 | 14x4 | 21x6 | 20x12 |

   `TINY` and `SMALL` have the same cell but different shapes.
8. **ST7789 only: scale (open point 5b).** Try `SCALE_1`, `_2` and `_3` and
   choose the default: `logical` in the log becomes 240x240, 120x120 or
   80x80. If the picture is garbled, lower `DISPLAY_ST7789_SPI_MHZ` to 10. If
   it is stable, you can try 40.

## 4. What to send me

- The serial `Display:` line, for each configuration tried.
- The `BENCH` output (test 5).
- The `heap: min free down to …` lines, if they appear, and at the end of the
  tests the output of the `wifi` command in the serial monitor.
- For each test, OK or what is seen. A photo helps for tests 2, 3 and 7.
- The font and rotation you want to keep (and for the ST7789 the scale): I set
  them as defaults in the board file.
