# Phase 3 – Joystick

Goal: the joystick moves the window comfortably and reliably. Already checked
in phase 2: the direction of the axes (`JOY_SWAP_XY` + `JOY_INVERT_X`) and the
button (each press switches between your position and the cursor). What
remains: speed, repetition, dead zone, WiFi interference and booting with the
button on GPIO2. Move on to phase 4 (overview, in reserve) or 5 only after
confirmation.

## 1. What is in the zip

- `RunCPM/display_term.h`, `RunCPM/console_telnet.h`: new serial command
  **`joy`** (below). The joystick's behaviour does not change.
- The board file does not change: all the values below are those in use.

### Values in use

The offsets are measured from the centre read at start-up, on a 0–4095 scale
(the centre is around 2300).

| `#define` | Value | Meaning |
|---|---|---|
| `JOY_THRESHOLD` | 1000 | the window moves when the lever is at least 1000 from the centre (about half travel) |
| `JOY_RELEASE` | 800 | below 800 the lever counts as back at rest |
| `JOY_FAST` | 1600 | from 1600 up (lever almost fully over) the repetition is fast |
| `JOY_REPEAT_DELAY_MS` | 300 | first step at once, the second after 300 ms |
| `JOY_REPEAT_MS` | 120 | then a step every 120 ms (about 8 a second) |
| `JOY_REPEAT_FAST_MS` | 40 | fully over, a step every 40 ms (25 a second) |
| `JOY_DEBOUNCE_MS` | 30 | button debounce |

`JOY_THRESHOLD`, `JOY_RELEASE` and the axes are in the board file. If the
other values need changing, I add them to the board file with the value we
decide.

## 2. The `joy` command

In the serial monitor type `joy` and press Enter. Two lines come out:

```
joystick: X raw 2344 (centre 2345, range 2330..2361 = 31), Y raw 2290 (centre 2290, range 2281..2302 = 21)
joystick: 0 window steps, 0 button presses since the last 'joy'; button released; move at 1000, rest below 800, fast from 1600 (offset from the centre)
```

- **raw**: the current reading.
- **range**: the lowest and highest reading since the last `joy`. With the
  lever still, the difference is the noise.
- **window steps**: how many times the window moved since the last `joy`.
- **button presses**: how many times the button changed mode.

Each `joy` resets the range and the counters, so the tests go like this: type
`joy` to reset, do the test, then type `joy` again to read the result.

## 3. Tests

1. **Booting with the joystick connected.** Switch off and on without touching
   the button: the board starts normally. The button is on GPIO2, a pin the
   chip reads at power-on: it must **not** be held while powering on. In the
   `Display: …` line of the log the two `joystick centre` values must be
   between 1000 and 3500 (last time they were 2344/2290).
2. **Lever at rest.** Without touching anything: `joy`, wait 1 minute, `joy`.
   Send me the second pair of lines. Expected: `0 window steps` and a range
   difference well below 800.
3. **WiFi interference.** As test 2, but with the BASIC program counting over
   telnet for at least 5 minutes, and the window still (move the lever once,
   so it does not follow the cursor). Expected: `0 window steps` and the
   window never moving by itself. Send me the `joy` lines.
4. **Dead zone.** Touch the lever and move it a little, in all four
   directions: the window must not move until you are at about half travel.
   Tell me whether it feels too stiff or too sensitive.
5. **One step at a time.** Push to half travel and release at once: the window
   must make **one** step, never two. Try 10 times in one direction, then
   `joy`: it must say `10 window steps`.
6. **Repetition.** Hold the lever at half travel: one step, a short pause,
   then about 8 steps a second. Hold the lever fully over: 25 steps a second.
   Tell me whether the speeds are comfortable.
7. **Full travel in all directions.** The centre is not at mid-scale (about
   2300 of 4095), so one side has less travel. Fully over to the right, left,
   up and down, the repetition must be fast in all four cases. With the lever
   held fully over, `joy` shows an end of the range near 0 or 4095.
8. **Release.** Letting go of the lever, the window stops at once, without an
   extra step. From left to right in one go, through the centre, the window
   changes direction without stopping.
9. **Diagonal.** Lever diagonally: the window moves on both axes.
10. **Button.** Press the button 6 times in a row, quickly, then `joy`: it
    must say `6 button presses`, and the log must show 6 `Display: button,
    …` lines, alternating. No press lost or doubled.

## 4. What to send me

- The `joy` lines of tests 2, 3, 5 and 10.
- For tests 4, 6, 7, 8 and 9: OK, or what is wrong, and whether you want to
  change a speed (slower or faster) or the sensitivity.
- If `heap:` or `WiFi:` lines appear during test 3, those too.
