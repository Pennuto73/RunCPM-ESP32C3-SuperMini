# Hardware

The board: an **ESP32-C3 SuperMini** on a custom PCB (the same PCB as the
PocketTape project) with a **microSD** socket, a socket for a small
**display** and a **KY-023 joystick**. GPIO10 drives a speaker and GPIO3 is
free for CP/M programs.

The manual's [§3](../README.md#3-hardware-and-pinout) has the pinout and the
wiring of every display; the board file is
[`RunCPM/hardware/esp32/esp32_c3_supermini.h`](../../RunCPM/hardware/esp32/esp32_c3_supermini.h).

## Schematic and PCB (EasyEDA)

The project on OSHWLab, with the schematic and the PCB in EasyEDA:
**<https://oshwlab.com/paolo.iocco/project_hsazzzwu>**

On the PCB, GPIO3 and GPIO10 are the pins of the PocketTape tape interface.
This firmware uses GPIO10 for the speaker and GPIO3 as the user I/O pin.

## Photos

![CP/M running on the board](photos/running.jpg)

*RunCPM at the `A0>` prompt on the ILI9163C 128×128 display (green text on
black), with the joystick at the right and the speaker stage at the top.*

| | |
|---|---|
| ![The board from above](photos/board-top.jpg) | ![The board from the front](photos/board-angle.jpg) |
| *From above: SuperMini (top left), speaker stage with the BC337 and the 8 Ω speaker, display on the microSD socket, HW-504 (KY-023) joystick* | *From the front: the display sits above the microSD module* |

![SuperMini and speaker stage](photos/detail.jpg)

*The SuperMini and the speaker stage: GPIO10 → base resistor → BC337, the
diode across the speaker, the series resistor to +3V3.*

## Bill of materials

| Part | Notes |
|---|---|
| ESP32-C3 SuperMini | build with USB CDC On Boot enabled (manual §3) |
| microSD socket (SPI) | FAT32 card, up to 32 GB; mind the quality of microSD-to-SD adapters |
| display (optional) | one of: Nokia 5110 (PCD8544) 84×48, 128×64 ST7565/ST7567, 128×64 I2C OLED (SSD1306/SH1106), 240×240 ST7789 without CS (GMT130 1.3"), 128×128 ST7735S or ILI9163C (1.44") |
| KY-023 analog joystick | only with a display; powered from **3V3**, not 5 V |
| speaker (optional) | a passive piezo with 100 Ω in series, or an 8 Ω speaker through an NPN transistor (manual §15) |
| NPN transistor for the speaker | BC337 (800 mA), base resistor 470 Ω–1 kΩ, 10 kΩ from base to GND, 1N4148 across the speaker, series resistor (manual §15) |
| capacitors | 100 µF on the supply of the speaker stage; 10 µF + 100 nF near the microSD socket suggested |

**The author's board:**
- the speaker stage has a BC337 with a 1 kΩ base resistor and 68 Ω in series
  with the speaker, on 3V3. It works. It is quieter than the 33 Ω on 5V of
  manual §15; going down to 15 Ω on 3V3 gives about +10 dB (calculated);
- the display is a red 1.44" ILI9163C, or the GMT130 ST7789 through an
  adapter from the Nokia socket (below).

## ESP32-C3 SuperMini pinout

Seen from above (chip side), USB-C at the top, as checked by the author on the
board (compare with the labels printed on yours: layouts vary a little
between makers):

```
                         ┌──────[ USB-C ]──────┐
     SPI MISO (SD)       │ IO5              5V │
     SPI MOSI (SD+disp)  │ IO6             GND │
     SD chip select      │ IO7             3V3 │
     blue LED, user out  │ IO8             IO4 │ SPI SCK (SD + display)
     display RST + BOOT  │ IO9             IO3 │ user I/O (in, out, analog)
     speaker             │ IO10            IO2 │ joystick button
     disp CE/CS, ST7789  │ IO20/RX         IO1 │ joystick axis
       SCK, OLED SDA     │                     │
     disp DC, OLED SCL   │ IO21/TX         IO0 │ joystick axis
                         └─────────────────────┘
```

## Pin summary

| GPIO | Use |
|---|---|
| 4 | SPI SCK (SD and display) |
| 5 | SPI MISO (SD) |
| 6 | SPI MOSI (SD and display) |
| 7 | SD chip select |
| 8 | blue LED, active low: disk activity; also an output for CP/M programs (port 1Ah). Strapping pin |
| 20 | display CS (ST7789: its SCK; OLED: SDA) |
| 21 | display D/C (OLED: SCL) |
| 9 | display reset (shared with BOOT, open drain) |
| 0, 1 | joystick axes (ADC1). The board file swaps and inverts the axes to match the PCB (`JOY_SWAP_XY`, `JOY_INVERT_X`) |
| 2 | joystick button (strapping pin) |
| 10 | speaker (78 kHz PWM) |
| 3 | user I/O for CP/M programs (ports 1Bh–1Dh): input, pull-up, pull-down, output, analog input (ADC1) |

Without a display (no `DISPLAY_TYPE_…` in `my_display.h`), GPIO0, 1, 2, 9, 20
and 21 are left as at reset.

## Adapter: Nokia 5110 socket → GMT130 ST7789

The 8-pin Nokia socket of the PCB, wired to the 7 pins of the GMT130 1.3"
ST7789 (`GND VCC SCL SDA RES DC BLK`). Checked by the author on the PCB.

| Socket pin (Nokia) | → GMT130 pin |
|---|---|
| 1 VCC | 2 VCC |
| 2 GND | 1 GND |
| 3 SCE (GPIO20) | 3 SCL |
| 4 RST (GPIO9) | 5 RES |
| 5 D/C (GPIO21) | 6 DC |
| 6 DN/MOSI (GPIO6) | 4 SDA |
| 7 SCLK (GPIO4) | not connected |
| 8 LED | 7 BLK |
