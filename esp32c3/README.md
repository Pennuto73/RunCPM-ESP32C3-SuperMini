# RunCPM on the ESP32-C3 SuperMini: telnet console + disks on SD

A port of [RunCPM](https://github.com/MockbaTheBorg/RunCPM) (CP/M 2.2, internal
CCP) to the **ESP32-C3 SuperMini**. The hardware is the same PCB as PocketTape
(same pinout, §3), but this is a project of its own:

- CP/M disks on a **FAT32 microSD card** over SPI (SdFat 2.x, bus shared with
  the display, CRC on every transfer);
- the CP/M console on a WiFi **telnet server** (port 23, `runcpm.local`);
- the USB serial port (CDC) used **only for debug logs**;
- the CP/M screen also on an optional **display** (Nokia 5110, 128×64
  ST7565/ST7567, 128×64 I2C OLED SSD1306/SH1106, 240×240 IPS ST7789 without
  CS, 128×128 ST7735S or ILI9163C), with a window moved by an analog
  **joystick** (§13);
- an emulated Hayes **WiFi modem** for CP/M communication programs, with
  **WTERM** (terminal, phonebook, XMODEM/YMODEM, scripts) on the SD card
  (§14);
- a **speaker** on GPIO10: BEL, notes queued by CP/M programs and an
  emulated YM2149 on the MSX ports, `.PSG` files with `PSGPLAY` (§15);
- two **user GPIOs** for CP/M programs: GPIO8 (also the disk LED) and GPIO3
  (§16).

Schematic and PCB on EasyEDA / OSHWLab:
<https://oshwlab.com/paolo.iocco/project_hsazzzwu> ([`hardware/`](hardware/README.md)).

This file is in `esp32c3/` and not in the root because upstream already has
`readme.md`: two files `README.md`/`readme.md` in the same folder clash on
Windows and macOS. The repository's main page on GitHub is
`.github/README.md`.

---

## Contents

1. [Versions used](#1-versions-used)
2. [What changes compared with upstream](#2-what-changes-compared-with-upstream)
3. [Hardware and pinout](#3-hardware-and-pinout)
4. [Network configuration](#4-network-configuration)
5. [Build and flash](#5-build-and-flash)
6. [Preparing the SD card](#6-preparing-the-sd-card)
7. [Use](#7-use)
8. [Serial log](#8-serial-log)
9. [Memory and flash](#9-memory-and-flash)
10. [Checks done](#10-checks-done)
11. [Files over HTTP](#11-files-over-http)
12. [Risks that cannot be checked without hardware](#12-risks-that-cannot-be-checked-without-hardware)
13. [LCD and joystick](#13-lcd-and-joystick)
14. [WiFi modem and WTERM](#14-wifi-modem-and-wterm)
15. [Speaker](#15-speaker)
16. [User GPIOs](#16-user-gpios)

---

## 1. Versions used

| Component | Version | Notes |
|---|---|---|
| RunCPM upstream | commit `12fc57a` (RunCPM 6.9) | starting point of the source |
| arduino-cli | 1.6.0 | |
| Core `esp32:esp32` | **4.0.0** | ESP-IDF v6.1.1, latest stable, builds without changes |
| Toolchain | `esp-rv32` 2512 (riscv32-esp-elf-gcc 15.2.0) | installed by the core |
| esptool | 5.3.1 | installed by the core |
| SdFat (Bill Greiman) | **2.3.0** | latest in the Library Manager (the 2.3.1 tag exists on GitHub but is not indexed) |
| or "SdFat - Adafruit Fork" | 2.3.103 | the author's Arduino IDE has this one: builds and works the same (a template picks `sdError()`/`error()`, the one difference used) |
| U8g2 (olikraus) | **2.36.19** | LCD, Library Manager, BSD-2 licence |
| Host tests | g++ 13.3.0, GNU make 4.3, Python 3 | Ubuntu 24.04 |

Core index: `https://espressif.github.io/arduino-esp32/package_esp32_index.json`.
No version is pinned: with these versions everything builds. If a future
version breaks the build, install exactly these:
`arduino-cli core install esp32:esp32@4.0.0`, `arduino-cli lib install SdFat@2.3.0`
and `arduino-cli lib install U8g2@2.36.19`. The author builds with the Arduino
IDE 1.8.13, core 3.3.12 and the Adafruit fork of SdFat, which works too.

---

## 2. What changes compared with upstream

Changes to upstream files (small, all behind `#ifdef`):

| File | Change |
|---|---|
| `RunCPM/RunCPM.ino` | includes the board file `esp32_c3_supermini.h`; in `setup()`: `BOARD_EARLY_INIT()`, LED off honouring `LEDinv`, `consoleBegin()` instead of waiting for the serial port, SD and CCP start logged on the serial port, `consoleHalted()` at the end of setup; in `loop()`: `consoleHaltedPoll()` |
| `RunCPM/abstraction_arduino.h` | the original console block (Serial) is wrapped in `#ifdef CONSOLE_TELNET … #else … #endif`; cache of open files (§6); `diskLed()` (the LED shared with port 1Ah); with `WIFI_MODEM` ports 10h–13h go to the modem, with `SOUND_SPEAKER` ports 14h–19h and A0h–A2h to the speaker, with `USER_IO` ports 1Ah–1Dh to the user GPIOs (`_HardwareIn`/`_HardwareOut`) |
| `RunCPM/ccp.h`, `RunCPM/cpm.h` | `QUIT` command; arrows, Home/End/Delete and command history in BDOS line input (`LINE_HISTORY`) |
| `RunCPM/abstraction_posix.h`, `RunCPM/Makefile.posix` | with `make posix MODEM=1`, `SOUND=1`, `GPIO=1` the same ports go to the modem, the speaker (notes to a log) and simulated GPIOs (for the PC tests) |
| `.gitignore` | ignores `wifi_secrets.h`, `build/`, the test binaries |

New files:

| File | Contents |
|---|---|
| `RunCPM/hardware/esp32/esp32_c3_supermini.h` | board file: **all** the pins with symbolic names (`SD_PIN_*`, `DISPLAY_PIN_*`, `JOY_PIN_*`, `LED_PIN`), SdFat in `SHARED_SPI`, `SDMHZ`, active-low LED, **all the display, font and joystick `#define`s** (§13), `boardEarlyInit()` (SCE high, display start), an empty `esp32bdos()` (BDOS 232, reserved) |
| `RunCPM/console_telnet.h` | telnet console: WiFi, mDNS, server, single session, buffers, `_kbhit/_getch/_getche/_putch/_clrscr`; `_putch` also feeds the LCD's virtual screen |
| `RunCPM/display_term.h` | console on the LCD: U8g2, "display" task, normal and overview modes, joystick reading |
| `RunCPM/display_render.h` | drawing of the window and of the overview with U8g2's C API (the same code runs in the host preview) |
| `RunCPM/display_st7789.h` | 240×240 IPS ST7789 display without CS: init, sending the rows as enlarged RGB565, SPI clock moved to GPIO20 during the transactions |
| `RunCPM/u8g2_canvas.h` | U8g2 on a buffer of any size, with the tile rows passed to a function (used by the ST7789 and by the preview) |
| `RunCPM/vterm_core.h` | 80×24 virtual screen and VT100/ANSI/ADM-3A parser with cell colours, **no Arduino dependencies** |
| `RunCPM/joystick_core.h` | joystick logic (swap/inversions, dead zone with hysteresis, repetition, debounce), **no Arduino dependencies** |
| `RunCPM/telnet_proto.h` | telnet state machine, **no Arduino dependencies** |
| `RunCPM/http_files.h` | HTTP server to download and upload files (on by default, `DISABLE_HTTP` to remove it, `HTTP_READ_ONLY` for download only): no HTTP with telnet active, telnet suspended during a transfer |
| `RunCPM/http_path.h` | from URL to SD path, with 8.3 validation, **no Arduino dependencies** |
| `RunCPM/network_config.h` | network configuration, ready; includes `wifi_secrets.h` if present (yours, not in the project) |
| `RunCPM/net_config.h` | reading `config.ini` (network and display), **no Arduino dependencies** |
| `RunCPM/cp437.h` | code page 437 ↔ UTF-8 for the telnet console (BBS frames), **no Arduino dependencies** |
| `RunCPM/display_colour.h` | ANSI colours on the ST7789: each panel pixel gets the colours of its cell, rotation included, **no Arduino dependencies** |
| `RunCPM/modem_core.h`, `modem_net.h`, `modem_port.h`, `modem_posix.cpp` | WiFi modem (§14): the modem in plain C++, the TCP connection, the ESP32 glue, the version for the posix build |
| `RunCPM/sound_core.h`, `sound_port.h`, `sound_posix.cpp` | speaker (§15): note queues and YM2149 in plain C++, the ESP32 timer and PWM, the posix version |
| `RunCPM/userio_core.h`, `userio_port.h`, `userio_posix.cpp` | user GPIOs (§16): the ports in plain C++, the ESP32 pins, the posix simulation |
| `RunCPM/build_opt.h` | `-DUSE_SD_CRC=2`: SdFat's CRC, passed by the core to every file, library included (§6) |
| `RunCPM/hardware/esp32/my_display.h.example` | template of `my_display.h`, the author's own display choice (§13; `my_display.h` is never in the project) |
| `tools/prepare_sd.sh`, `tools/sd/AUTOEXEC.TXT`, `tools/sd/config-example.ini`, `tools/sd/modem-example.ini` | preparing the SD card; examples of `config.ini` and `modem.ini` |
| `tools/sd/A0/BENCH.Z80`, `BENCH.COM` | CP/M benchmark written for this project (CPU, disk, telnet console), copied to `A/0/` by `prepare_sd.sh` |
| `tools/sd/A0/TE.COM`, `ZMC.COM`, `WTERM.COM` | the modified TE editor, the ZMC file manager, the WTERM communication program (§6, §14) |
| `tools/sd/A0/BEEP.*`, `PSGPLAY.*`, `DEMO.PSG`, `MELODY.BAS`, `PLAY.BAS`, `PLAY3.BAS`, `PSGDEMO.BAS`, `GPIO.BAS` | sound and GPIO programs and examples (§15, §16) |
| `tools/midi2play.py`, `tools/mkdemo_psg.py`, `tools/psgplay/` | on the PC: MIDI to PLAY/PLAY3 strings, the demo `.PSG`, a Linux `.PSG` player with the firmware's YM2149 (§15) |
| `tools/build_esp32c3.sh` | build/upload with arduino-cli and the right flags |
| `tests/telnet/` | host tests of the telnet state machine and of CP437/UTF-8 (g++) |
| `tests/http/` | host tests of the HTTP path validation and, with a simulated SD card and WebServer, of listing, upload, delete, rename and display settings (g++) |
| `tests/config/` | host tests of reading and rewriting `config.ini` (g++) |
| `tests/display/` | host tests of the virtual screen and of the joystick (g++); optional PNG preview with U8g2's real fonts |
| `tests/modem/`, `tests/posix/run_modem.py` | modem tests with a fake network and SD card; WTERM in the posix build against a test BBS (lrzsz) |
| `tests/sound/`, `tests/userio/`, `tests/tools/` | sound engine, user GPIO ports, `midi2play.py` and `psgplay` (g++, Python 3) |
| `tests/posix/run_session.py`, `tests/run_tests.sh` | posix build + automatic CP/M session; runs all the host tests |
| `esp32c3/PHASE1_TEST.md` … `PHASE7_TEST.md`, `esp32c3/OPEN_POINTS.md` | test procedures of the phases, open points and the history of the test plan |
| `esp32c3/AUDIT.md` | phase 8: final code review, fixes, known limits, what to do before publishing |
| `esp32c3/display_preview.png` | preview generated by the firmware's drawing code (§13) |
| `esp32c3/wterm/` (`wterm.c`, `build.sh`, `README.md`, MIT licence) | WTERM's source |
| `esp32c3/te/` | complete source of the modified TE (GPL) |
| `esp32c3/zmc/` | notes on ZMC |
| `esp32c3/hardware/` | EasyEDA link, pins, bill of materials, photos |
| `.github/README.md` | English description of the project, the repository's main page on GitHub |
| `esp32c3/README.md` | this file |

---

## 3. Hardware and pinout

Board: ESP32-C3 SuperMini. FQBN: `esp32:esp32:nologo_esp32c3_super_mini:CDCOnBoot=cdc`.

Schematic and PCB: <https://oshwlab.com/paolo.iocco/project_hsazzzwu> (EasyEDA /
OSHWLab). Bill of materials, adapter for the ST7789 and photos:
[`hardware/`](hardware/README.md).

**`USB CDC On Boot: Enabled` is mandatory**: GPIO20/21 are UART0's pins and
the PCB uses them for the display, so `Serial` must be the USB CDC. The board
file gives a compile error if the option is off.

| GPIO | Name in the board file | Use |
|---|---|---|
| 4 | `SD_PIN_SCK` = `DISPLAY_PIN_SCK` | SPI SCK (SD + display) |
| 5 | `SD_PIN_MISO` | SPI MISO (SD only) |
| 6 | `SD_PIN_MOSI` = `DISPLAY_PIN_MOSI` | SPI MOSI (SD + display) |
| 7 | `SD_PIN_CS` | SD chip select |
| 8 | `LED_PIN`, `USER_OUT_PIN` | blue LED, active low (`LEDinv 1`): disk activity; also an output for CP/M programs (port 1Ah, §16). Strapping pin: nothing may hold it low while the board enters download mode |
| 20 | `DISPLAY_PIN_SCE` | display CS (active low), driven **high** at boot before SPI and SD |
| 21 | `DISPLAY_PIN_DC` | display D/C |
| 9 | `DISPLAY_PIN_RST` | display reset, shared with BOOT: a **low open-drain** pulse at start-up, never driven high, then an input with pull-up |
| 0 | `JOY_PIN_X` | joystick VRx (ADC1) |
| 1 | `JOY_PIN_Y` | joystick VRy (ADC1) |
| 2 | `JOY_PIN_SW` | joystick button to GND, internal pull-up: the window follows the cursor or not (§13). **Strapping pin**: do not hold it at power-on |
| 10 | `SPEAKER_PIN` | speaker: a 78 kHz PWM for the BEL, the notes and the YM2149 of CP/M programs (§15); `-1` = no speaker |
| 3 | `USER_IO_PIN` | input, output or analog input for CP/M programs (ports 1Bh–1Dh, §16; ADC1 channel 3); left as at reset until a program sets its mode |

**ST7789 240×240 display without CS** (e.g. GMT130 1.3", pins `GND VCC SCL SDA
RES DC BLK`, with `DISPLAY_TYPE_ST7789`): it uses 4 GPIOs, the same as the
Nokia minus SCK.

| Module pin | Connection | Note |
|---|---|---|
| GND, VCC | GND, 3V3 | |
| SCL | **GPIO20** (where the Nokia has SCE) | **dedicated** clock, not GPIO4 |
| SDA | GPIO6 (MOSI, shared with the SD card) | |
| RES | GPIO9 | same open-drain pulse as the Nokia |
| DC | GPIO21 | |
| BLK | 3V3 or unconnected | backlight always on (the module usually has a pull-up) |

Comparison of the displays (same GPIOs):

| GPIO | Nokia 5110 / 128×64 / ST7735 / ILI9163 | ST7789 (GMT130) | OLED 128×64 I2C |
|---|---|---|---|
| 4 | CLK / SCK | — (**not** connected to the display) | — |
| 6 | DIN / SDA (MOSI) | SDA | — |
| 20 | CE / CS | SCK (some modules: SCL) | SDA |
| 21 | DC / RS (A0) | DC | SCL |
| 9 | RST / RESET | RES | — |
| 3V3 | VCC (+ LED) | VCC, BLK | VCC |
| GND | GND | GND | GND |

**I2C OLED 128×64** (e.g. Heltec 0.96", 4 pins `VCC GND SCL SDA`, with
`DISPLAY_TYPE_OLED_I2C`): SDA → GPIO20, SCL → GPIO21, VCC → 3V3, GND. It is on
its own I2C bus (Wire), not on the SD card's SPI bus. Controller SSD1306
(usual on 0.96") or SH1106 (usual on 1.3"), chosen with `DISPLAY_OLED_DRIVER`;
I2C address `DISPLAY_OLED_I2C_ADDRESS` as printed on the module (0x78, or 0x7A
with the address jumper moved).

**TFT ST7735S 128×128** (e.g. "1.44' SPI 128*128 V1.1", 8 pins `VCC GND CS
RESET A0 SDA SCK LED`, with `DISPLAY_TYPE_ST7735`): it has a CS, so it sits on
the shared SPI bus like the Nokia: CS → GPIO20, RESET → GPIO9, A0 → GPIO21,
SDA → GPIO6, SCK → GPIO4, LED (backlight) → 3V3, VCC → 3V3, GND. In colour,
with the same drawing as the ST7789. Its 8 pins are in the same order as
those of the author's Nokia 5110 module (1 VCC, 2 GND, 3 SCE, 4 RST, 5 D/C, 6
DN(MOSI), 7 SCLK, 8 LED), so it plugs into the same header.

**TFT ILI9163C 128×128** (`DISPLAY_TYPE_ILI9163`): the same module look, the
same 8 pins and wiring as the ST7735, another controller. The controller is
not printed on these modules: with the wrong display type the panel shows
only vertical bands, so try the other one. The author's red "1.44' SPI
128*128 V1.1" is an ILI9163C (works on the board).

The board file has a wiring line next to each display type. The display is
chosen in `RunCPM/hardware/esp32/my_display.h` (§13), with one
`#define DISPLAY_TYPE_…`; in the board file they are all commented out, so
without `my_display.h` there is no display.

```
  ESP32-C3 SuperMini            GMT130 1.3" ST7789
  ------------------            ------------------
  GND  ------------------------ GND
  3V3  ------------------------ VCC
  GPIO20 ---------------------- SCL
  GPIO6  ---------------------- SDA   (GPIO6 = MOSI, also goes to the microSD)
  GPIO9  ---------------------- RES
  GPIO21 ---------------------- DC
  3V3  ------------------------ BLK   (or BLK unconnected: backlight on)
  GPIO4  -- microSD SCK only, NOT to the display
```

Without CS the display would take the SD traffic for itself too; that is why
it does not get the common clock: the SPI clock signal is moved from GPIO4 to
GPIO20 (GPIO matrix) only during the display's transactions, then put back on
GPIO4. Outside those, GPIO20 stays high (SPI mode 3 idle level), so the display
sees no edges and ignores the SD data on MOSI. GPIO4 must not be connected to
the display.

KY-023 joystick: `GND` → G, `+5V` → **3V3** (not 5 V: the analog outputs would
exceed the inputs' maximum voltage), `VRx` → GPIO0, `VRy` → GPIO1, `SW` →
GPIO2. On the PCB the axes need `JOY_SWAP_XY` and `JOY_INVERT_X`, both on in
the board file (checked in phase 2, §13).

- SD: SPI at `SDMHZ` = 20 MHz by default. To lower it: `SDMHZ=10
  tools/build_esp32c3.sh` (or `-DSDMHZ=10` in the build flags, or change the
  value in the board file).
- SdFat is configured with `SdSpiConfig(SD_PIN_CS, SHARED_SPI | USER_SPI_BEGIN,
  SD_SCK_MHZ(SDMHZ))`: `SHARED_SPI` (exact name in SdFat 2.3.0, value 0)
  releases the bus after each operation; `USER_SPI_BEGIN` because
  `RunCPM.ino` calls `SPI.begin(4, 5, 6, 7)`.
- `SDFAT_FILE_TYPE 1`: defined in `RunCPM.ino` and passed with
  `-DSDFAT_FILE_TYPE=1` to the whole build (library included) by
  `tools/build_esp32c3.sh`. `SPI_DRIVER_SELECT` in SdFat 2.3.0 is 0 by default
  (checked in `SdFatConfig.h`).
- `board_digital_io` is **not** defined: BDOS calls 220–222 would let CP/M
  programs reconfigure any GPIO, including those that must not be touched.

---

## 4. Network configuration

### `config.ini` on the SD card

The network settings are in **`config.ini`**, a text file in the root of the
microSD card, read at every boot before the WiFi. To change them, edit it on
the PC and restart the board, without rebuilding. A commented example is
`config-example.ini` (copied to the SD card by `tools/prepare_sd.sh`, source in
`tools/sd/`): rename it to `config.ini` and fill it in.

```ini
; comment (also # at the start of a line); [sections] are ignored
ssid     = network-name
password = network-password
hostname = runcpm
ip       = dhcp
```

| Key | Value |
|---|---|
| `ssid` | WiFi network name, 1–32 characters |
| `password` | 8–63 characters (or 64 hex digits); empty for an open network |
| `hostname` | the board's name on the network: `name.local` for telnet and the browser, DHCP name, title of the web pages. Letters, digits and `-` (not first or last), at most 32 |
| `ip` | `dhcp` (default) or a fixed address like `192.168.1.50`, which also needs `gateway` |
| `gateway` | e.g. `192.168.1.1` |
| `subnet` (or `netmask`) | default `255.255.255.0` |
| `dns` | default the gateway |
| `<display>.contrast` | display contrast, 0–255 (`nokia`, `12864`; brightness on the `oled`; the colour displays have none). Also set from the web page (below) |
| `<display>.rotation` | display rotation in degrees: 0 or 180 (`nokia`, `12864`, `oled`), 0, 90, 180 or 270 (`st7789`, `st7735`, `ili9163`). Also from the web page |
| `<display>.fg`, `<display>.bg` | colour displays (`st7789`, `st7735`, `ili9163`): default text and background colour. A name (`green`, `amber`, `white`, `lightblue`, `yellow`, `cyan`, `black`, `darkblue`, `darkgrey`), `0xRRRR` (RGB565) or `#RRGGBB`. Also from the web page |
| `disk_led` | `on` (default) or `off`: `off` unhooks the board's LED from the disk activity, so only CP/M programs drive it (port 1Ah, §16). Also `yes`/`no`, `1`/`0`, `true`/`false`. Also from the web page |
| `contrast`, `rotation`, `fg`, `bg` | without a display name (files written before the per-display settings): for every display that has no line of its own |

**Display settings per display type.** The same microSD card can go into
boards with different displays, so each display type has its own lines,
with its name in front: `nokia`, `12864`, `oled`, `st7789`, `st7735`,
`ili9163`. The
firmware uses only the lines of the display it was built for; what is not
there keeps the default of the board file (`DISPLAY_ROTATE_*`,
`DISPLAY_5110_CONTRAST`, `DISPLAY_TFT_FG`, …). For example:

```ini
nokia.contrast  = 60
nokia.rotation  = 180
st7789.rotation = 90
st7789.fg       = green
st7789.bg       = black
st7735.fg       = amber
```

A line that a display cannot take (`nokia.rotation = 90`,
`st7789.contrast = 10`, `nokia.fg = green`) is reported in the log and
ignored.

- Keys are not case-sensitive. The value is everything after `=`, without
  leading and trailing spaces: a password can contain spaces, `;`, `#` and
  `=`. To keep spaces at the ends, write the value in quotes. So comments go
  on lines of their own.
- A wrong line is reported on the serial log with its number and skipped;
  the other lines still apply. Example: `config: config.ini line 4:
  hostname: 1-32 letters, digits or '-' …`.
- A setting missing from `config.ini` keeps the value of `network_config.h`
  (for example `NET_HOSTNAME`, `NET_STATIC_IP`).
- Save it as UTF-8 or ANSI text (Notepad is fine); a UTF-16 file is reported
  and not read. At most 4 KB.
- Neither CP/M nor the HTTP server sees the root of the SD card: `config.ini`
  cannot be reached from there. But it holds the password in clear: anyone
  holding the microSD card can read it.
- The boot log says what was used, for example:

  ```
  [RunCPM] config: config.ini read
  [RunCPM] config: WiFi "home" from config.ini, reserve "home-ext" from wifi_secrets.h
  [RunCPM] config: hostname runcpm2, IP from DHCP
  ```

### Display from the web page

The HTTP server's home page (`http://runcpm.local/`, §11) has the **Display**
box at the bottom: contrast (0–255, Nokia, 128×64 and OLED), rotation (only
the values the display accepts) and, on the colour displays, text and
background colour. *Apply and save* changes the display at once and writes
the lines of this display type in `config.ini` (`st7789.rotation`,
`st7789.fg`, …; the lines of the other displays are not touched):

- the other lines stay as they are (comments, password, order, Windows or Unix
  line ends); a missing key is added at the end; if there is no `config.ini`,
  it is created with a comment line and the display lines (the WiFi then
  stays the one of `wifi_secrets.h`);
- the new file is written first as `CONFIG.TMP` and then replaces
  `config.ini`. If the board switches off half way, at the next boot the log
  says what was done: `CONFIG.TMP` becomes `config.ini` if that is missing,
  otherwise it is deleted and `config.ini` stays as it was;
- if writing fails (card write-protected, full, removed) the page says so:
  the display has changed all the same, but at the next reset it goes back;
- the joystick does not change with the rotation: it is fixed on the PCB,
  and the rotation is for a display module mounted another way. If the
  whole board is turned instead (the lever turns with it), define
  `JOY_FOLLOWS_ROTATION` in `my_display.h`;
- not present with `HTTP_READ_ONLY`, with `DISABLE_HTTP` or without
  `DISPLAY_CONSOLE`; like the rest of the server, it answers only while no
  telnet client is connected.

The lines in `config.ini` take precedence over `DISPLAY_5110_CONTRAST`,
`DISPLAY_12864_CONTRAST`, `DISPLAY_OLED_CONTRAST`, `DISPLAY_ROTATE_*`,
`DISPLAY_TFT_FG` and `DISPLAY_TFT_BG`, which stay the starting value when the
lines are missing. Order: the display's own line (`st7789.rotation`), then
the line without a name (`rotation`), then the board file. A setting the
display does not accept is reported in the log and ignored. The log says
when the settings came from `config.ini`: `config: display settings for
ST7789 240x240 (st7789.*) read from config.ini`, then `Display: rotation 90
degrees, text green on black`.

### `wifi_secrets.h`, the fallback WiFi (optional)

Before `config.ini`, the WiFi name and password were only in
**`wifi_secrets.h`**, a file of yours that the project does not contain, never
overwrites and never sends (it is in `.gitignore`). Now it is optional and
acts as a fallback:

- if `config.ini` is missing, has no `ssid` or the SD card cannot be read,
  the WiFi of `wifi_secrets.h` is used;
- if both are there and differ, after `WIFI_FALLBACK_FAILS` (5) failed
  attempts with one, the other is tried, and so on (`WiFi: 5 failed attempts,
  now trying "…" from wifi_secrets.h`);
- with neither, the WiFi does not start and the log says so (`config: no WiFi
  network: …`).

Contents, two lines:

```c
#define WIFI_SSID "network-name"
#define WIFI_PASSWORD "password"
```

It goes **in the sketch folder**, next to `network_config.h`
(`RunCPM/wifi_secrets.h`). The Arduino libraries folder
(`~/Arduino/libraries/wifi_secrets/`) **no longer works**: for an optional file
the Arduino builder does not search the libraries, and the build goes on
without it (checked with arduino-cli).

### `network_config.h`

The other settings are in `RunCPM/network_config.h`, a normal project file
already set for this board: when the project is updated it is replaced whole,
without editing it by hand.

| Macro | Default | Meaning |
|---|---|---|
| `WIFI_SSID`, `WIFI_PASSWORD` | — | optional, in `wifi_secrets.h`: the fallback WiFi (above) |
| `WIFI_FALLBACK_FAILS` | 5 | failed attempts before trying the other WiFi (`config.ini` ↔ `wifi_secrets.h`) |
| `NET_HOSTNAME` | `"runcpm"` | DHCP hostname, mDNS name (`runcpm.local`) and title of the web pages, if `config.ini` has no `hostname` |
| `TELNET_PORT` | `23` | |
| `NET_STATIC_IP`, `NET_GATEWAY`, `NET_SUBNET`, `NET_DNS` | not defined → DHCP | if `config.ini` has no `ip`; octets separated by commas, e.g. `192, 168, 1, 50`; `NET_SUBNET` defaults to `255,255,255,0`, `NET_DNS` to the gateway |
| `WIFI_TXPOWER` | `WIFI_POWER_8_5dBm` | reduced TX power: at full power the SuperMini of this PCB does not connect (`reason 2`), checked in phase 1. It applies to the connection attempts (set before and after `WiFi.begin()`). Commented out = full power |
| `WIFI_TXPOWER_CONNECTED` | `WIFI_POWER_19_5dBm` | power once connected: at 8.5 dBm the access point loses many of the board's packets (telnet stalled for seconds, `MISSING_ACKS`); after connecting every power works; in a short test with the `tx` command there were no stalls at 17 and 19.5 dBm (phase 1). `WIFI_TXPOWER` comes back at every new attempt. Commented out = stays at `WIFI_TXPOWER` |
| `WIFI_BOOT_DELAY_MS` | 0 | delay of the first attempt after the boot scan (phase 8: 3 s did not change the failed attempts, so 0) |
| `WIFI_NO_ROAMING` | not defined | defined: the access point chosen when connecting is kept until the connection drops (no automatic move with a weak signal) |
| `WIFI_ROAM_RSSI` | -70 | below this average signal (dBm) a better access point is searched in the background |
| `WIFI_ROAM_DELTA` | 8 | move to another access point only if it is at least this many dB stronger |
| `WIFI_AP_SKIP_DB` | 10 | after a failure, move to another AP only if it is at most this much weaker |
| `WIFI_ROAM_CHECK_MS` | 30000 | pause between two searches; it doubles (up to 5 min) while nothing better is found |
| `WIFI_BSSID`, `WIFI_CHANNEL` | not defined | `WIFI_BSSID` (with or without channel) ties the board to one access point: no scan, no roaming. Values from the `WiFi: AP …` lines of the boot log. `WIFI_CHANNEL` alone: normal roaming, but searching only that channel |
| `WIFI_NO_SCAN_LOG` | not defined | defined: no list of access points in the boot log |
| `TELNET_FLUSH_MS` | 20 | maximum age of buffered output: after this many ms it is sent even if the buffer is not full |
| `TELNET_OUTBUF_SIZE` | 1436 | output buffer, as large as a TCP packet: a program printing short lines sends a few large packets instead of one packet per line (less memory taken in the network stack when the network stalls) |
| `TELNET_LINE_FLUSH` | 0 | 1: each line is sent at once, as up to phase 3 (together with `TELNET_OUTBUF_SIZE` 256 it goes back to the old behaviour) |
| `TELNET_STALL_MS` | 30000 | a client that accepts no data for this long is closed |
| `TELNET_BLOCK_LOG_MS` | 500 | `telnet: output blocked N ms by the network` on the serial log when sending stays stuck at least this long |
| `TELNET_NO_REPLAY` | not defined | defined: no screen redraw on connection (for clients that are not ANSI terminals) |
| `TELNET_UTF8` | 1 | console bytes 80h–FFh are code page 437 and go to the client as UTF-8, UTF-8 keys come back as CP437 (§14); 0 = bytes as they are |
| `WIFI_RETRY_MS` | 15000 | only with `WIFI_BSSID`: if the WiFi stays down this long a reconnection is forced |
| `CONSOLE_MIRROR_SERIAL` | not defined | also copies the console output to the serial port |
| `DISABLE_HTTP` | not defined | if defined, removes the HTTP server (§11), on by default |
| `HTTP_READ_ONLY` | not defined | if defined, the HTTP server only allows downloads: no upload, nothing is written to the SD card |
| `HTTP_UPLOAD_MAX` | 8388608 | largest uploaded file (8 MB, the largest CP/M file) |
| `HTTP_PORT` | `80` | |

`WiFi.setSleep(false)` (lowest latency) and `WiFi.persistent(false)` (the
credentials are not written to NVS).

**Choice of the access point (roaming, default).** With a mesh network or
repeaters the same SSID comes from several access points. Without `WIFI_BSSID`
the firmware:

1. before every connection attempt scans (~1.5 s) and joins the strongest
   access point with that SSID (`WiFi: joining AP … channel … RSSI …, TX
   power …`);
2. if the attempt fails, it skips that access point for a minute and tries the
   next one, but only if it is at most 10 dB weaker (`WIFI_AP_SKIP_DB`): a
   much weaker access point would fail anyway (seen in phase 1: −85 dBm,
   `AUTH_EXPIRE`), so the strong one is tried again;
3. once connected it measures the signal every 2 s (average); if it stays
   below `WIFI_ROAM_RSSI`, it searches in the background and moves to an
   access point at least `WIFI_ROAM_DELTA` dB stronger (`WiFi: roaming to AP
   …`). The move takes 1–2 s: the telnet session stays open, it only stops
   for a moment. It does not move during an HTTP download.

The WiFi driver's automatic reconnection is off in this mode: the firmware
does it, choosing the access point every time.

At boot the first attempt often fails (`AUTH_FAIL`, `AUTH_EXPIRE`) and the
next one succeeds within a few seconds: a limit of the SuperMini's radio,
investigated in phase 8 (`AUDIT.md`).

---

## 5. Build and flash

### With arduino-cli (recommended)

```sh
arduino-cli config add board_manager.additional_urls \
    https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32@4.0.0
arduino-cli lib install SdFat@2.3.0
arduino-cli lib install U8g2@2.36.19

# WiFi: config.ini in the root of the SD card (§4); RunCPM/wifi_secrets.h optional
tools/build_esp32c3.sh                                       # build only
tools/build_esp32c3.sh -u -p /dev/ttyACM0                    # build + upload
```

The script passes `--fqbn
esp32:esp32:nologo_esp32c3_super_mini:CDCOnBoot=cdc,PartitionScheme=huge_app`
and `-DSDFAT_FILE_TYPE=1`; useful variables: `ARDUINO_CLI`,
`ARDUINO_CLI_CONFIG`, `SDMHZ`. It is the same as:

```sh
arduino-cli compile --fqbn esp32:esp32:nologo_esp32c3_super_mini:CDCOnBoot=cdc,PartitionScheme=huge_app \
  --build-property "compiler.cpp.extra_flags=-DSDFAT_FILE_TYPE=1" \
  --build-property "compiler.c.extra_flags=-DSDFAT_FILE_TYPE=1" RunCPM
```

If the upload does not start: hold BOOT, press and release RESET, release
BOOT.

### With the Arduino IDE

1. Install the ESP32 core 4.0.0 or 3.3.12 (Boards Manager, URL
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`),
   **SdFat** (Library Manager: 2.3.0 by Bill Greiman, or "SdFat - Adafruit
   Fork" 2.3.103; both tested) and **U8g2 2.36.19 by olikraus** (Library
   Manager).
2. Write `config.ini` in the root of the microSD card (WiFi SSID and
   password, §4). `wifi_secrets.h` in the sketch folder is optional.
3. Open `RunCPM/RunCPM.ino` (the folder must be called `RunCPM`), board
   **Nologo ESP32C3 Super Mini**, **USB CDC On Boot: Enabled** (the default for
   this board), **Partition Scheme: Huge APP (3MB No OTA/1MB SPIFFS)** (see
   "Partitions" below). Build and upload. `build_opt.h` (SD CRC, §6) must
   stay in the sketch folder: the IDE shows it as one more tab.

There is no need to edit `SdFatConfig.h`: `RunCPM.ino` already defines
`SDFAT_FILE_TYPE 1` before including SdFat, and the library sources do not
depend on that value (checked: build without extra flags, same size).
`SPI_DRIVER_SELECT` is already 0 by default.

### Partitions

The ESP32-C3's 4 MB of flash are divided into partitions. The default scheme
gives 1.25 MB to the program, another 1.25 MB to a second copy for updates
over WiFi (OTA) and 1.5 MB to an internal file system (SPIFFS). This firmware
uses neither OTA nor SPIFFS: the CP/M disks are on the microSD card. With the
default scheme the firmware already took 95%.

Recommended scheme: **Huge APP (3MB No OTA/1MB SPIFFS)**, in the IDE's *Tools
→ Partition Scheme* menu (`PartitionScheme=huge_app` with arduino-cli;
`tools/build_esp32c3.sh` already uses it). The program gets 3 MB and the
firmware takes 39–42% of it (§9). The same menu exists in cores 3.3.12 and 4.0.0.

- At the first upload with the new scheme the IDE also rewrites the partition
  table: nothing else is needed. The WiFi configuration saved by the core
  (`nvs` partition) is at the same position in all the schemes.
- The remaining MB of SPIFFS is unused. A scheme without SPIFFS can be made
  with a `partitions.csv` in the sketch folder, but it is not needed: 3 MB are
  plenty.
- It also works with the default scheme, as long as the firmware fits.

---

## 6. Preparing the SD card

Card formatted **FAT32** (not exFAT: `SDFAT_FILE_TYPE 1` supports FAT16/FAT32
only).

```sh
tools/prepare_sd.sh /media/$USER/SDCARD        # add --force to overwrite
```

The script creates `A/0/`, extracts the master disk `DISK/A0.zip` into it
(upstream's `readme.md` calls it `A.ZIP`), adds the programs of this port from
`tools/sd/A0/`, copies `tools/sd/AUTOEXEC.TXT`, `config-example.ini` and
`modem-example.ini` to the root and reports names that are not valid for CP/M.
It does not overwrite existing files without `--force`; it never creates,
changes or deletes `config.ini` (yours, with the password). It uses `unzip`
or, if missing, Python 3.

### Layout

```
/AUTOEXEC.TXT     optional: one CP/M command line (max 125 characters)
/config.ini       network and display settings (§4); example: /config-example.ini
/modem.ini        modem settings and phonebook (§14); example: /modem-example.ini
/UPLOAD.TMP       temporary file of the HTTP upload (§11), normally absent
/A/0/             drive A:, user area 0  (master disk)
/A/1/ … /A/F/     user areas 1…15 of A: (created when needed with USER n; 10–15 = A–F)
/B/0/             drive B: (create the folder by hand or with FORMAT B:)
…
/P/0/             up to P:
```

- **User areas** are mandatory (RunCPM ≥ 3.7): a file directly in `/A/` is
  not visible.
- **Upper-case 8.3 names**: CP/M only knows `FILENAME.EXT` names of at most
  8+3 characters. Use upper-case 8.3 names, without special characters (`< >
  . , ; : = ? * [ ]`). A lower-case 8.3 name (`pip.com`) works all the same on
  FAT, because RunCPM converts it to upper case and FAT is not case-sensitive,
  but not on the posix build. **Long names** (`wordstar.com`, `Long Name.txt`)
  cannot be used: RunCPM reads the long name and does not shorten it to 8+3.
  Rename them before copying (e.g. `WS.COM`).
- **Files kept open (fast writes).** The original RunCPM opens and closes the
  file on the SD card for every 128-byte CP/M record, and every close rewrites
  the data sector and the directory entry on the card: on phase 1's 2 GB card
  BENCH measured 0.75 KB/s for writing (64 KB in 85 s), less than a floppy.
  Here the last two files used (for example `PIP`'s source and destination)
  stay open: they are closed, and so written to the card, by any other file
  operation (directory, search, delete, rename, loading a program, HTTP
  download) and in any case **after 1 s** without accesses
  (`FILE_CACHE_IDLE_MS`). Removing power or the card within that second can
  lose the last records written.
- **`EXIT` before switching off.** It ends CP/M, writes every open file to
  the card (also right after a write, e.g. `EXIT` as the last line of a
  `.SUB`) and says `RunCPM halted, files written: safe to power off`; the
  LED then blinks. A key press reboots.
- **CRC on every SD transfer.** SdFat does not check it in SPI mode by
  default: a bit garbled on the wires (long jumpers, 20 MHz, the bus shared
  with the display) would go unnoticed, and in the address of a write
  command it writes a sector in the wrong place (the FAT, another file):
  broken cluster chains, a file that was only read (`D.COM`) damaged.
  `RunCPM/build_opt.h` (`-DUSE_SD_CRC=2`, a table-driven CRC-CCITT) is
  passed by the ESP32 core to every file it compiles, SdFat included: the
  card then refuses a garbled command or data block, and SdFat a garbled
  read, with an error instead of wrong data. Every card error is written to
  the serial log, for example `SD: card error 0x1A (Read CRC error), data
  0x00; 1 since boot`: CRC errors point to the wiring or the speed (lower
  `SDMHZ`); broken chains without any error point to a power cut or a reset
  during a write. The boot log says `CRC on` (or `CRC OFF` when
  `build_opt.h` is missing from the sketch folder). Cost: a CRC of 512 bytes
  per sector, a fraction of the time the 512 bytes take on the bus at 20 MHz
  (estimated, not measured; `BENCH` shows the speed).
- `AUTOEXEC.TXT` runs at **every** CCP start (boot, end of every program,
  Ctrl-C), because `BOOTONLY` is `FALSE` in `globals.h`. The example only does
  `ECHO …`. To not use it: `--no-autoexec` or delete the file.

### Starting software

That of the master disk (79 files), including `Z80ASM`, `ASM`, `MAC`, `DDT`,
`ZSID`, `PIP`, `STAT`, `ED`, `TE` (editor), **`MBASIC`**, `SUBMIT`, `XMODEM`,
`UNZIP`, `FORMAT`, `EXIT`, `INFO`, `ZEXDOC/ZEXALL`, plus the CCP sources.

**`TE.COM`** is replaced by a version modified for this project
(`tools/sd/A0/TE.COM`, complete source and GPL licence in `esp32c3/te/`): the
letters to press in the menus and the key names are shown in bold over
telnet and on the ST7789 (in white), and Backspace deletes to the left (Delete to the right).
`tools/prepare_sd.sh` puts it in place of the master disk's one, if that was
not modified.

**`ZMC.COM`** (`tools/sd/A0/ZMC.COM`, MIT licence, notes in `esp32c3/zmc/`) is
a two-panel, Norton Commander style file manager, built from the source at
<https://github.com/lu1pvt/zmc-cpm>.

**`WTERM.COM`** (`tools/sd/A0/WTERM.COM`, written for this project, source
and MIT licence in `esp32c3/wterm/`) is the communication program for the
WiFi modem (§14): terminal, phonebook, XMODEM/YMODEM, capture, scripts.

Also **`BENCH`** (`tools/sd/A0/`, written for this project, source `BENCH.Z80`
included): in a few seconds it measures

- **CPU**: a Z80 loop of 24 T-states repeated for 3 s; the result is the clock
  a real Z80 would need to do the same work ("MHz Z80 equivalent");
- **disk**: writes, reads back and deletes `BENCH.$$$` (64 KB) on the current
  drive, in KB/s;
- **console**: 100 lines of 80 bytes, one character at a time with BDOS 2 as
  almost every program does; with telnet connected it is the real speed of
  the link in bytes/s (with no client the output is discarded and the number
  does not count).

The results appear at the end, after the lines of the console test, and each
is compared with a typical early-1980s CP/M machine ("= N.NN times …,
faster/slower"):

| Measure | Reference | How precise |
|---|---|---|
| CPU | Z80 at 4 MHz | exact |
| Disk, write | 5.25" double-density floppy, about 5 KB/s | estimate: depends on machine and format |
| Disk, read | the same floppy, about 10 KB/s | estimate |
| Console | 9600 baud serial terminal = 960 bytes/s | exact |

The disk test also checks the data: each record carries its number and on
reading back BENCH checks that they all arrive, in the right order (`Disk
data: read back correctly`, otherwise `ERRORS`). The time comes from RunCPM's
BDOS call 248 (milliseconds since boot), so BENCH only works on RunCPM. To
rebuild it on the board: `Z80ASM BENCH/F`.

### Other programs (Turbo Pascal, WordStar, …)

They are neither included nor downloaded. Copy them from the PC, with
upper-case 8.3 names, into the user area you want, for example:

```
/A/0/TURBO.COM  /A/0/TURBO.MSG  /A/0/TURBO.OVR    Turbo Pascal 3 on A:
/B/0/WS.COM     /B/0/WSOVLY1.OVR /B/0/WSMSGS.OVR   WordStar on B:
```

Many programs must be configured for a VT100/ANSI terminal (WordStar:
`WSCHANGE`/`INSTALL`, Turbo Pascal: `TINST`).

Turbo Pascal 3 for CP/M highlights the menu letters with two intensities, but
only if the two sequences are set in `TINST` (Screen installation). For the
telnet ANSI terminal: "normal video" = `ESC [ 1 m` (bold), "low video" = `ESC
[ 0 m`; in TINST they are called START HIGHLIGHTING (`27 91 49 109`) and END
HIGHLIGHTING (`27 91 48 109`), already like that in the `ANSI` definition.
"Send a reset string to the terminal" must also be enabled with `27 91 48
109`, otherwise after leaving Turbo Pascal the terminal stays bold (checked by
the author). The ST7789 shows the bright intensity in white
(`DISPLAY_TFT_FG_BOLD`); the monochrome displays ignore intensities.

Bold (`ESC [ 1 m`) must also be visible in the PC's terminal. **Windows
Terminal** by default shows it only as a brighter colour, which changes
nothing on the default text colour: in the profile set Appearance → **Intense
text style** → "Bold font with bright colours" (`"intenseTextStyle": "all"`),
checked by the author. Quick test from the PC: `printf 'normal \033[1mBOLD\033[0m
normal\n'`.

### Transferring files

Basic method: switch off, take out the microSD card, copy from the PC, put it
back and switch on. Do **not** remove the card with the board on: RunCPM does
not handle hot swapping (a reboot is needed).

To **take** and **put** files on the SD card without removing it there is the
HTTP server (§11): from the browser, `http://runcpm.local/A/0/`.

---

## 7. Use

1. Power the board. CP/M starts **at once**: it waits neither for the telnet
   client nor for the serial port. Before the CCP, RunCPM estimates the CPU
   speed (upstream): a few seconds.
2. Connect: `telnet runcpm.local` (or the IP seen in the serial log).
3. The screen is redrawn as it was (`A0>` prompt or a running program); if it
   is empty press **Enter**.

### Session

- **One client at a time.** A new client **replaces** the current one (even
  a dead connection); the old one gets `*** Session taken over by another
  client ***` and is closed.
- If the client disconnects, **CP/M carries on** (even when stopped at the
  prompt or waiting for a key). The next client re-attaches to the **same
  session**.
- With no client the output goes only to an 80×24 virtual screen and the
  input is empty: a program waiting for a key keeps waiting.
- **On connection the screen is redrawn** (ANSI sequences: clear, rows,
  cursor position): the start message, the `A0>` prompt or the running
  program are seen at once. For a client that is not an ANSI terminal define
  `TELNET_NO_REPLAY`.
- Dead connections: TCP keepalive (after 30 s, 3 probes every 10 s) and close
  if the client accepts no output for `TELNET_STALL_MS` (30 s, e.g. a
  suspended client).
- **A WiFi drop of a few seconds does not close the telnet session**: the IP
  stays the same after the reconnection, so the TCP connection survives; the
  output waits and starts again. If the WiFi does not come back within
  `TELNET_STALL_MS`, the client is closed.
- **`QUIT`** at the prompt closes the telnet connection: CP/M stays at the
  prompt, with memory and files as they were; whoever connects next finds the
  screen again (with `Bye. CP/M keeps running: telnet again to come back.`).
  In the log `telnet: client … dropped (QUIT command)`. With telnet closed the
  HTTP server is available again. It is a command of the internal CCP (the
  default one): with a CCP on disk (`CCP_DR`, `CCP_ZCPR3`, …) it is not there.
  The client shows its own close (`Connection closed by foreign host.` with
  Linux `telnet`).
- `EXIT` (or a missing SD card) stops CP/M: the client sees `RunCPM halted.
  Press any key to reboot.` (so does whoever connects later, with the screen
  redraw); a key restarts the board.
- Blue LED: it blinks with disk accesses; a continuous double blink = CP/M
  halted.
- The same screen appears on the **LCD** from boot, even without a telnet
  client; the joystick moves the visible window (§13).
- With telnet closed, files can be downloaded from `http://runcpm.local/`.
  During a download a new telnet client waits with a notice and gets in by
  itself when the transfer is over (§11).

### Telnet

- On opening, the server sends `IAC WILL ECHO`, `IAC WILL SGA`, `IAC DO SGA`:
  character mode, echo done by CP/M.
- Input: `IAC` and `SB…SE` filtered; unknown options refused with
  `WONT`/`DONT`; `CR LF` and `CR NUL` become a single `CR`; `IAC IAC` → 0xFF;
  `IAC IP` → Ctrl-C (0x03); other commands (`NOP`, `AYT`, `BRK`, …) ignored.
  UTF-8 keys (accented letters) become code page 437 bytes (`TELNET_UTF8`).
- Output: bytes 80h–FFh sent as UTF-8 (code page 437, §14; with
  `TELNET_UTF8 0` as they are, 0xFF doubled); a 1 436-byte buffer (one TCP
  packet) sent when full, after 20 ms and before waiting for a key;
  `setNoDelay(true)`. Up to phase 3 the buffer was 256 bytes and was also sent
  at every line end (`TELNET_LINE_FLUSH`).

### Keys (reference client: Linux `telnet`, VT100/ANSI)

| Key | Reaches CP/M as | Notes |
|---|---|---|
| Backspace | 0x7F (DEL) or 0x08 | BDOS line input (and so the CCP) treats **both** as "delete to the left": no mapping needed |
| Ctrl-C | 0x03 | warm boot at the prompt / interrupts the programs that check it; if the client sends `IAC IP` (e.g. `send ip`) it is turned into 0x03. If the program does not read it within 2 s (`TELNET_BREAK_MS`), the firmware stops it and goes back to the prompt (below) |
| Ctrl-S / Ctrl-Q | 0x13 / 0x11 | passed to CP/M (output pause) |
| Enter | CR | `CR LF`/`CR NUL` reduced to `CR` |
| Arrows, Home, End, Delete | `ESC [ …` (or `ESC O …`) sequences | passed as they are to programs, which usually expect the WordStar keys (Ctrl-E/X/S/D). In BDOS **line input** (CCP prompt, PIP, ED, DDT…) with `LINE_HISTORY` (on, below) they are interpreted: ←/→ move the cursor, Home/End go to the start/end of the line, Delete deletes the character under the cursor; ↑/↓ recall the last commands, at the CCP prompt only |
| F1…, PgUp, PgDn | `ESC [ …` sequences | passed to programs; ignored in line input |
| Ctrl-] | — | escape key of the `telnet` client (`telnet>` prompt; `quit` to leave) |

**Command history** (`LINE_HISTORY 5` in `esp32_c3_supermini.h`; commented out
= upstream's line editor). At the `A0>` prompt the **↑** arrow offers the last
commands again, one at a time from the most recent, up to 5; **↓** goes back,
and past the most recent gives back the line being typed. The recalled command
can be corrected before Enter. A command equal to the previous one is not
repeated in the list; beyond the fifth, or with ↑/↓ outside the prompt, the
bell rings. The list is in RAM and is lost at reset. Upstream's keys remain:
Ctrl-W recalls the last line (also outside the prompt), Ctrl-_ lists the
editing keys (Ctrl-A/F left/right, Ctrl-B start/end, Ctrl-G delete under the
cursor, Ctrl-K to the end of the line, Ctrl-U the whole line, Ctrl-X to the
start of the line). An `ESC` pressed on its own in line input is discarded (it
had no effect before either).

Some programs (e.g. MBASIC) treat DEL "the old way" (they echo the deleted
character). If you prefer Backspace to send 0x08, set it in the terminal
emulator (an option like "Backspace sends ^H"): in character mode the
`telnet` client forwards the byte the terminal produces as it is. The
firmware does no mapping.

**Ctrl-C that the program does not read.** In CP/M 2.2 Ctrl-C interrupts
nothing by itself: it works at the prompt, in line input and in the programs
that check the keyboard (MBASIC does). A program that prints without ever
reading the keyboard (for example a compiled BASIC in a loop) would never
stop. So, if a Ctrl-C stays unread for `TELNET_BREAK_MS` (2000 ms, in
`network_config.h`; 0 = off), at the next console write the firmware ends the
program and goes back to the prompt (warm boot), prints `^C` and logs
`telnet: ^C not read by the program for 2000 ms, back to the CP/M prompt`. As
with a reset, a file the program was writing may be left incomplete. It does
not apply to a program that writes nothing to the console (pure
computation): there the reset remains.

`nc`/netcat does not negotiate telnet: it works, but in line mode and with
local echo.

---

## 8. Serial log

**Commands from the serial monitor** (line ending "Newline" or "Both NL &
CR"), for the WiFi tests:

| Command | Effect |
|---|---|
| `tx 15` | power once connected set to 15 dBm, now and after every reconnection, until reboot (values 2–21, also `tx 19.5`); connection attempts stay at `WIFI_TXPOWER` |
| `tx` | current power |
| `wifi` | AP, RSSI, channel, power, IP, free memory (heap) and minutes since boot |
| `joy` | only with `DISPLAY_CONSOLE`: joystick readings (current, centre, minimum and maximum), window steps and button presses since the last `joy`, then resets (PHASE3_TEST §2) |

It is used to find the right power without rebuilding: the connection happens
at `WIFI_TXPOWER` (8.5 dBm), then `tx` raises it and you watch whether the
`output blocked` lines disappear (or with `ping` from the PC).

USB CDC serial port (115200, any speed works). Writes have timeout 0
(`Serial.setTxTimeoutMs(0)`): with no host connected the emulation never
blocks. With the port closed the C3's USB keeps the most recent bytes in the
transmit buffer, raised to 4 KB (`SERIAL_LOG_BUFFER`): opening the monitor
after the boot still shows the log from the start (as long as it does not
exceed 4 KB). Expected example:

```
[RunCPM] RunCPM 6.9 on ESP32-C3 SuperMini, telnet console
[RunCPM] boot: last reset: power on or RESET button
[RunCPM] config: config.ini read
[RunCPM] config: WiFi "home" from config.ini
[RunCPM] config: hostname runcpm, IP from DHCP
[RunCPM] WiFi: connecting to "home" as runcpm
[RunCPM] WiFi: AP 12:34:56:78:9A:BC channel 6 RSSI -52 dBm WPA2/WPA3 11n 11ax, 4 other networks on this channel
[RunCPM] WiFi: AP 12:34:56:78:9A:C0 channel 1 RSSI -80 dBm WPA2 11n, 2 other networks on this channel
[RunCPM] WiFi: scan: 11 networks, 2 with SSID "home"
[RunCPM] WiFi: joining AP 12:34:56:78:9A:BC channel 6 RSSI -52 dBm, TX power 8.50 dBm
[RunCPM] http: file server on port 80, download, upload, delete, rename (only while no telnet client)
[RunCPM] SD: OK, FAT32, 15193 MB, SPI 20 MHz, CRC on
[RunCPM] CP/M: CCP started
[RunCPM] WiFi: connected to "home" (config.ini), IP 192.168.1.50 (telnet runcpm.local port 23)
[RunCPM] WiFi: AP 12:34:56:78:9A:BC, RSSI -58 dBm, channel 6, TX power 19.50 dBm
[RunCPM] heap: free …, min free …, largest block …
[RunCPM] mDNS: runcpm.local
[RunCPM] Display: PCD8544 84x48, logical 84x48, font 4x6, view 21x8, joystick centre …/…
[RunCPM] telnet: client 192.168.1.20 connected, RSSI -58 dBm, AP 12:34:56:78:9A:BC channel 6
[RunCPM] telnet: output blocked 1250 ms by the network, RSSI -84 dBm
[RunCPM] WiFi: signal -78 dBm from AP 12:34:56:78:9A:BC, moving to a stronger one
[RunCPM] WiFi: roaming to AP 12:34:56:78:9A:C0 channel 1 RSSI -55 dBm, TX power 8.50 dBm
[RunCPM] WiFi: connected to "home" (config.ini), IP 192.168.1.50 (telnet runcpm.local port 23)
[RunCPM] telnet: client 192.168.1.20 dropped (closed by peer), RSSI -60 dBm
[RunCPM] telnet: session 312 s, sent 48211 bytes, received 380, network pauses over 200 ms: 3, longest 1250 ms, weakest RSSI -84 dBm
```

The WiFi lines come in the background, so they can appear before or after the
SD lines. `CP/M: CCP started` repeats at every warm boot (end of a program,
Ctrl-C at the prompt). `Display: …` is there only with `DISPLAY_CONSOLE`.
WiFi disconnects: `WiFi: disconnected (reason N)`; the typical cases are 201
(network not found: wrong SSID or out of range), 15, 202 or 204 (wrong
password; but one or two at boot followed by `connected` are the board's
failed first attempts, §4) and 2 (authentication expired: on the SuperMini it
is usually solved by `WIFI_TXPOWER WIFI_POWER_8_5dBm` in `network_config.h`,
or it is a far access point of the same network: after the failure the
firmware moves to the next). The RSSI value of the disconnect line is that of
the access point being used or tried.

Every time a telnet session closes, the `telnet: session …` line summarises
the duration, the bytes sent and received, how many times the network stopped
for at least 200 ms and the longest stall (the PC was not receiving the data:
packets lost and retransmitted) and the weakest signal seen during the
session. To compare two sessions (a fast one and a slow one) these lines and
the `connected` ones (AP and RSSI on entry) are enough.

`WiFi: 16 receive buffers (WIFI_RX_BUFFERS)` (core 3.x) says that the WiFi
was started with 16 receive buffers instead of the core's 32: the first
screens of a BBS in many small packets took all 32 (~74 KB) and left a few
hundred bytes of heap; with 16 the same call kept at least 12 KB free, at
the same speed (OPEN_POINTS 11). With core 4.x (ESP-IDF 6) it cannot be
done from the sketch and the log says so.

`boot: last reset: …` says why the chip restarted: `power on or RESET
button` (the C3 does not tell them apart), `USB (firmware upload or reset
from the PC)`, `software restart` (`EXIT`), `crash (panic)`, `task
watchdog`, `interrupt watchdog`, `brownout (supply voltage dropped)` and a few
rare ones. A restart nobody asked for shows here after the reboot. After a
crash a second line follows, once: `boot: crash saved: task "T", PC …, RA …,
mcause …, mtval …: reason`. It comes from the core dump that ESP-IDF writes
into the `coredump` partition of the Huge APP scheme; the firmware erases it
after logging it. PC and RA are code addresses: with the `.elf` of the same
build they give the function (`riscv32-esp-elf-addr2line -pfe RunCPM.ino.elf
PC RA`).

Other possible lines:
- `heap: N allocation(s) failed (the last: B bytes, in F), …`: the memory was
  not enough for an allocation (F is the allocator function); counted inside
  the allocator and logged within 2 s by the service task, followed by a
  `net: right after a failed allocation …` picture of the TCP connections
  (§14).
- The log is formatted on the stack: Arduino's `Serial.printf` takes heap
  memory for lines over 64 characters, and would lose just the lines written
  when the heap is empty.
- `WiFi: joined AP X, not the chosen Y (retry by the WiFi core)`: after the
  first failed attempt the ESP32 core retries by itself, once, the previous
  AP, in parallel with the firmware's choice; AP `X` is the one in use.
- `heap: min free down to N (free now …, largest block …), telnet …, uptime …
  min`: the minimum free memory since boot has dropped by at least 8 KB
  (`HEAP_LOG_STEP`) since the last report; it also says whether a client was
  connected and whether the output was stalled by the network.
- `telnet: client … dropped (…), WiFi not connected`: the client drops when
  the WiFi is already off (for example at the restart after `EXIT`).
- `http: … POST … refused: sent by a page of another site (Origin …)`: see
  §11.

SD errors: `SD: init failed (error 0x.., data 0x..)` (SdFat codes, see
`SdCardInfo.h`).

---

## 9. Memory and flash

**Current firmware** (freeze, commit 9c0185b: speaker, YM2149, user GPIOs,
SD CRC included), Huge APP scheme, default `network_config.h`:

| Core | Display | Flash (app) | Static RAM |
|---|---|---|---|
| 4.0.0 | Nokia 5110 | **1 331 277 bytes**, 42% of 3 145 728 | 144 528 bytes |
| 4.0.0 | none | 1 287 231 bytes, 41% | 135 216 bytes |
| 3.3.12 | ILI9163C | 1 277 635 bytes, 41% | 145 340 bytes |
| 3.3.12 | none | 1 230 637 bytes, 39% | 133 204 bytes |

With the default partition scheme (1 310 720 bytes) the Nokia build on core
4.0.0 no longer fits. The table below was measured earlier (core 4.0.0,
before the speaker, the GPIOs and the CRC): its differences between the
options still hold.

Build with the versions of §1, the FQBN given, Huge APP partition scheme
(3 145 728 bytes for the program; with the default scheme the maximum is
1 310 720):

| Item | Value |
|---|---|
| Flash (app), default (full HTTP + Nokia display + `config.ini` with display from the web, command history, WiFi modem) | **1 303 169 bytes**, 41% of 3 145 728 (with the default scheme it would be 99% of 1 310 720) |
| with `DISPLAY_TYPE_12864` | 1 303 295 bytes, 41% (OLED: 1 303 109) |
| with `DISPLAY_TYPE_ST7735` | 1 306 165 bytes, 41% (RAM: 145 248 bytes: 512-byte page buffer) |
| with `DISPLAY_TYPE_ST7789` | 1 306 245 bytes, 41% (RAM: 145 984 bytes, +3.5 KB: 960-byte page buffer, row hashes, colour map; the panel drawn at 240×240) |
| with `HTTP_READ_ONLY` | 1 285 739 bytes, 41% |
| with `DISABLE_HTTP` | 1 253 951 bytes, 40% |
| without a display (no `DISPLAY_TYPE_…`) | 1 252 181 bytes, 40% |
| without `WIFI_MODEM` | 1 284 605 bytes, 41% (the modem costs 18.5 KB of flash and 5.6 KB of RAM) |
| `config.ini` (phase 6) | +5.5 KB |
| Static RAM (`.data` + `.bss`) | **142 448 bytes** (64 KB of it = the Z80's RAM; telnet output buffer 1436 bytes; display: virtual screen and copy 2×1.9 KB plus their colours 2×1.9 KB, U8g2 buffer 0.5/1 KB; modem: buffers 2 KB + 1.1 KB; 133 008 without display, 136 824 without modem) |
| Heap at boot (linker estimate: from `_heap_start` to the end of DRAM) | ~206 KB |
| Free heap after the WiFi connection | **measured (phase 1, without SD card and display)**: 112 824 bytes free, minimum 109 716, largest block 102 388. The initial estimate (~135–145 KB) was optimistic: WiFi + lwIP + mDNS + HTTP server take ~90 KB. With the current firmware, about 89 KB free at boot; with a telnet client and network stalls the minimum can drop to 23–25 KB, then the memory comes back (OPEN_POINTS 12m–12q) |

The real values of free heap, minimum and largest block are printed on the
serial log when the WiFi gets its IP.

---

## 10. Checks done

On the PC (the board tests are in the `PHASE*_TEST.md` files and in
`OPEN_POINTS.md`):

1. **Builds** with `esp32:esp32:nologo_esp32c3_super_mini:CDCOnBoot=cdc`: OK,
   no warnings in the new files (upstream's warnings remain: `NOP` redefined,
   parentheses in `abstraction_arduino.h`, SdFat's `istream`). Also built with
   all the options of `network_config.h` on (static IP, `WIFI_TXPOWER`,
   `CONSOLE_MIRROR_SERIAL`), both with HTTP (default) and with `DISABLE_HTTP`.
2. **Host tests of the telnet state machine** (`tests/telnet/`, g++ without
   Arduino, also with AddressSanitizer/UBSan and clang): `IAC IAC`, `WILL/DO`
   refused, `DONT/WONT`, `SB…SE` (also split between two segments and with an
   escaped 0xFF), `CR LF`/`CR NUL`/`CR` + `IAC`, `IAC IP`, ignored commands,
   reset between clients, initial negotiation, CP437 ↔ UTF-8. 43 checks, 0
   errors.
   **HTTP path tests** (`tests/http/`): drives and user areas, 8.3 names,
   upper/lower case, `%xx`, `..` (also encoded), encoded `/` and `\`, spaces,
   NUL, UTF-8, query string, buffer too small. 61 checks, 0 errors. HTTP
   operations with a simulated SD card and WebServer (listing, upload, delete,
   rename, display settings, POSTs from other sites refused): 95 checks, 123
   with the display.
   **Audit (phase 8, `AUDIT.md`)**: all the tests also with AddressSanitizer
   and UBSan, and fuzzing with random bytes of the parsers that receive data
   from outside (display terminal, telnet filters, UTF-8, HTTP paths,
   `config.ini`, `modem.ini`): no errors.
3. **Posix build** (`make posix build`) with the SD card prepared by
   `prepare_sd.sh`, driven through a pseudo-terminal
   (`tests/posix/run_session.py`): boot up to `A0>`, `DIR *.COM`, `Z80ASM
   CONSOLE7/F` (assembles and creates `CONSOLE7.COM`), `Z80ASM BENCH/F` and
   `BENCH` (results present, test file deleted), backspace 0x08 and DEL 0x7F,
   Ctrl-C at the prompt, command history and editing keys, `EXIT`. All OK. The
   Python branch of `prepare_sd.sh` (without `unzip`) was tested too.
4. **Display and joystick** (`tests/display/`, g++ without Arduino, also with
   AddressSanitizer/UBSan): virtual screen (writing, VT100 deferred wrap,
   scrolling, BS, TAB, `_clrscr`, `ESC[…H/A/B/C/D/G/d/J/K/L/M/P/@`, `ESC
   7/8/D/M/E/c`, ignored sequences leaving nothing on screen (also `ESC
   P/]/_` strings and intermediates), ADM-3A `ESC =`, `^K ^L ^Z ^^`, 8-bit
   characters kept for code page 437; scrolling region `ESC[t;b r`; the BBS
   sequences `ESC[s/u/E/F/a/e/`/I/Z/X/S/T/b`, `ESC[…m` colours with reverse,
   bold, 256 colours and RGB, erasing with the background, the VT100 graphics
   set with `SO`/`SI`), overview density, window limits, joystick (swap and
   inversions in the right order, threshold/hysteresis, normal and fast delay
   and repetition, change of direction, debounce). 212 checks, 0 errors.
   **All the variants built**: Nokia and 128×64, the four fonts, rotation,
   `JOY_SWAP_XY`/`JOY_INVERT_*`, alternative ST7567 driver, 5110 contrast,
   display off; two fonts on together give the expected error. ST7789 with
   different fonts, with and without rotation, overview and
   `DISPLAY_ST7789_INVERT`, with and without colours; `DISPLAY_TYPE_12864` +
   `DISPLAY_TYPE_ST7789` together give the expected error.
   **Preview** (`esp32c3/display_preview.png`): the firmware's drawing code
   with the real U8g2 drivers on the host (null I/O), to check fonts, cells and
   overview; for the ST7789 it goes through `u8g2_canvas.h` (also the
   repeated-tile path of `clearDisplay`) and checks that the panel is covered
   entirely. For the colours (`preview_colours.png`, not in the package) a BBS
   menu with backgrounds, reverse, 256 colours and RGB on the Nokia, the
   128×64 and the ST7789 at 0°, 90°, 180° and 270°; and the real output of
   `ZMC` in the Linux build, drawn with line frames.
5. **WiFi modem** (phase 7): `tests/modem/`, the modem with a fake network and
   SD card (AT commands, echo, numeric answers, dialling with every outcome,
   telnet with negotiation and doubled FFh, `+++`/`ATO`/`ATH`, DTR, connection
   closed by the other side, phonebook and `modem.ini` written by hand or by
   `AT&W`/`AT&Z`, also with an SD card that does not save,
   `modem-example.ini`): 109 checks, 0 errors. `tests/posix/run_modem.py`:
   WTERM in the posix build against a test BBS on localhost with lrzsz's
   `sz`/`rz`: 31 checks (list in `esp32c3/wterm/README.md`). All the variants
   built, also without `WIFI_MODEM`, without warnings.

To run the host checks again: `tests/run_tests.sh` (the WTERM test needs
lrzsz; without it, it is skipped).

---

## 11. Files over HTTP

FTP was dropped as an option. In its place there is a small **HTTP server**,
on by default: it is removed with `#define DISABLE_HTTP` in
`network_config.h`, and with `#define HTTP_READ_ONLY` only the download
remains. It is built and tested on the host (paths and names; listing, upload,
delete and rename with a simulated SD card and WebServer: `tests/http`); the
hardware test is phase 5 (`PHASE5_TEST.md`).

| URL | Answer |
|---|---|
| `http://runcpm.local/` | list of the drives present (A:…P:) and, at the bottom, the display's contrast and rotation (§4) |
| `/A/` | user areas of A: |
| `/A/0/` | files of A: user 0, with size and a selection box; at the bottom the *Delete...* and *Rename...* buttons and the form to upload a file |
| `/A/0/PIP.COM` | downloads the file (`Content-Disposition: attachment`) |
| `POST /A/0/` | uploads, deletes or renames files in A: user 0 (sent by the page's forms) |
| `POST /` | the display's contrast and rotation, applied and saved in `config.ini` |

### Upload

At the bottom of a user area's file list there is the form: choose the file,
optionally tick *replace a file with the same name* and press *Upload*. The
answer is a page with the result and the link back to the list.

- **Names**: CP/M 8.3 names only (1–8 characters, dot, 0–3 characters; no
  spaces nor `* ? . , ; : = [ ] < > | / \`). Lower case becomes upper case
  (`conta.bas` → `CONTA.BAS`). An invalid name is refused and nothing is
  written: rename it on the PC.
- **Size**: at most 8 MB (`HTTP_UPLOAD_MAX`), the largest CP/M 2.2 file. If
  the browser declares a larger file up front, the board closes the
  connection without reading it (the browser may show a connection error
  instead of the page with the reason; the serial log says it).
- **Only into a user area that already exists** (the `A/0`, `B/0`, … folder on
  the SD card). For a new user area: `USER n` and a file saved by CP/M, or the
  folder created from the PC.
- **Temporary file**: the data goes to `UPLOAD.TMP` in the root of the SD
  card, where CP/M does not look, and the file gets its name in the user area
  only once all of it has arrived. An interrupted upload (browser closed, WiFi
  down) leaves nothing in the CP/M drives and an old file with the same name
  stays as it was.
- **Overwriting**: a file with the same name is **not** replaced (`409`,
  "already exists"), unless the box is ticked. Reloading the result page
  repeats the upload: without the box it is harmless.
- **CP/M is paused** while the file arrives, as for the download. Better to
  upload with CP/M at the prompt (`A>`): a program that has that very file open
  would not notice that it changed.
- Serial log: `http: upload A/0/CONTA.BAS, 1234 bytes in 56 ms` (with `, old
  file replaced` if replaced), or the reason for the refusal.

### Delete and rename

In the file list every file with a CP/M name has a box. Tick the files and
press *Delete...* or *Rename...*: a **confirmation page** always opens, and
only that page's button changes the SD card.

- **Delete...**: the page lists the chosen files (`not found, will be skipped`
  for those that are no longer there) and asks *Delete N files from A: user
  0? This cannot be undone.* *Yes, delete* deletes them and shows the result
  file by file; *Cancel* goes back to the list without changing anything.
- **Rename...**: one file at a time (with several boxes ticked it gives an
  error). The page offers the current name in a text field: write the new name
  and press *Rename*. The new name must be a CP/M 8.3 name (lower case becomes
  upper case) and **must not exist already**: a rename never replaces another
  file (`409`, "already exists. Nothing changed").
- Only the files of the user area in the address: no paths, no folders, no
  names with `*` or `?`.
- The forms use POST: a link opened or prefetched by the browser cannot delete
  or rename anything. Reloading the result page repeats the operation: for a
  deletion already done it answers `not found`.
- As for the upload: only with no telnet client, and better with CP/M at the
  prompt.
- Serial log, one line per file: `http: delete A/0/PROVA.TXT: deleted` (or
  `not found`, `is a folder, not deleted`, `SD error, not deleted`) and `http:
  renamed A/0/PROVA.TXT to TEST.TXT`.
- With `HTTP_READ_ONLY` the boxes and buttons do not appear and the requests
  are refused (`405`).

### Rules

- **Telnet and HTTP never overlap.** The rules are applied under the same
  mutex as the console, so there is no race between a download starting and a
  telnet client connecting:
  1. **telnet active → no HTTP**: every request gets `503 … telnet session
     active`;
  2. **telnet off → HTTP possible**;
  3. **HTTP transfer in progress → telnet suspended until the end**: a telnet
     client that connects is accepted, gets `RunCPM: HTTP file transfer in
     progress, telnet starts when it completes...` and waits. When the
     transfer is over (within 10 ms) it gets `transfer complete, telnet
     session starting.` and enters the CP/M session, without reconnecting. If
     another telnet client connects meanwhile, it replaces the waiting one, as
     for normal sessions.

  With a telnet client waiting, new HTTP requests get 503: telnet does not
  stay suspended forever if several files are downloaded in a row.
- A browser that stops reading does not keep telnet suspended for long: after
  about 10 s without progress the sending stops (`NetworkClient::write` gives
  up after 10 attempts of 1 s) and the browser reports the download as
  incomplete.
- **Writes only on request**: the server writes only `UPLOAD.TMP` and the
  uploaded file, deletes a file with the same name only if the upload's box is
  ticked, and deletes or renames only the files confirmed on the confirmation
  page. With `HTTP_READ_ONLY` it writes nothing.
- **A single task on the SD card**: requests are served by the emulator task
  (from `_kbhit`, `_getch` and the "CPU halted" loop), never by the telnet
  task, so SdFat is never used by two tasks at once.
- Paths validated by `http_path.h`: only `/[A-P]/[0-F]/NAME.EXT` 8.3, no `..`,
  no subfolders. Files with non-8.3 names appear in the list but cannot be
  downloaded. Names with spaces (`SPACEINNAME`) cannot be downloaded.
- No authentication: meant for a trusted local network.
- **No requests from other sites** (phase 8): a POST (upload, delete, rename,
  display settings) that the browser declares as coming from a page of
  another site (`Origin` header) gets 403 and changes nothing. Without this
  check any web page, opened on a PC of the network, could delete files on
  the SD card with a hidden form. Requests without `Origin` (curl, scripts)
  are served as before.
- mDNS also announces the `_http._tcp` service.

### Measured cost (core 4.0.0)

| Item | Cost |
|---|---|
| Flash | **+48 KB** with upload, delete, rename and display from the web (+6.3 KB for delete and rename, +6.3 KB for the display from the web including the rewriting of `config.ini`), +31 KB with `HTTP_READ_ONLY` (core 4.0.0, Nokia display, no modem: 1 271 609 bytes against 1 222 587 with `DISABLE_HTTP`) |
| Static RAM | +0.4 KB |
| Heap during a request | a few KB (request parsing, a listening socket on port 80 plus one connection with its TCP buffers); a 512 B buffer on the loop task's stack |

### Details and limits

- The core's `WebServer` by default does `delay(1)` at every call without a
  client: it is turned off (`enableDelay(false)`), otherwise CP/M would slow
  down by up to 20%.
- While a file is being sent or received **CP/M is paused** (but nobody is
  using it, since telnet is closed or waiting).
- Requests are served only when CP/M polls the keyboard. If a computing
  program without I/O was left running, the browser waits or times out.
- If a CP/M program is writing the file, the downloaded copy may be half
  done. The SD card is not at risk.
- `FS.h` (included by `WebServer`) would redefine SdFat's
  `FILE_READ`/`FILE_WRITE`: `http_files.h` protects them with
  `push_macro`/`pop_macro`.

### Not done, for now

- **The board downloading a URL** (HTTP client): +17 KB in plain HTTP, +184 KB
  in HTTPS, which **does not fit** in the default partition (104%) and needs
  about 40 KB of heap during the handshake. A CP/M-side command would also be
  needed, so a change to upstream's `ccp.h` or `cpm.h` or a command in the
  telnet console. Not recommended.

## 12. Risks that cannot be checked without hardware

- **Watchdog with a single core.** The emulator runs in the loop task
  (priority 1) without yielding the CPU while it executes Z80 code. In core
  4.0.0 the task watchdog does not check the idle task
  (`CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0` not set) and the loop task is
  not subscribed, so it should not fire; WiFi/lwIP and the telnet task
  (priority 2) have higher priority and pre-empt the emulator. To check: no
  reset during long programs without I/O (e.g. `ZEXALL`), and that WiFi
  traffic does not slow the emulation down too much. If `enableLoopWDT()` is
  ever enabled, it must be fed inside `Z80run`.
- **WiFi stability of the SuperMini** (critical ceramic/PCB antenna): if it
  disconnects often, try `WIFI_TXPOWER WIFI_POWER_8_5dBm`. The firmware
  reconnects by itself; the CP/M session is not touched. Seen on the board:
  the first attempts at boot often fail (§4, `AUDIT.md`).
- **SD card at 20 MHz on the shared bus**: the display's capacitive load on
  SCK/MOSI, track length, quality of the SD module (5 V → 3.3 V regulator and
  level shifter). If read errors/`init failed` appear, lower `SDMHZ` (10, then
  4). Some 5 V SD modules do not put MISO in high impedance: not a problem
  today (the display has no MISO), it would be with another SPI device with
  MISO.
- **GPIO20 before `setup()`**: between reset and `boardEarlyInit()` the
  display's SCE floats (input), and the ROM bootloader writes on GPIO21 (U0TXD
  = the display's D/C). Harmless as long as there is no SPI clock; the display
  is then reset.
- **I2C OLED**: tried on the board (Heltec 0.96" two-colour, SSD1306,
  address 0x78): it works, all fonts.
- **128×64 display**: ST7565/ST7567 modules (GMG12864-06D included) differ in
  column offset, bias and contrast. If the picture is shifted, mirrored or
  blank, change `DISPLAY_12864_DRIVER` (alternatives in the board file) and
  `DISPLAY_12864_CONTRAST`.
- **ST7789 display without CS** (`DISPLAY_TYPE_ST7789`): tried on the board
  with a GMT130 (SCALE 2, 27 MHz, colours): it works, readable and in colour
  (the author). What follows remains for other modules and settings. The module must accept SPI mode 3 (true of the most common modules
  without CS); if the picture is missing or broken try a lower
  `DISPLAY_ST7789_SPI_MHZ` (10) and check the SCL → GPIO20 wire (not GPIO4).
  Without CS the controller never resynchronises: a single spurious edge on
  GPIO20 shifts all the following bytes until the reset; the code keeps
  GPIO20 high outside the transactions, but it must be checked that moving the
  clock between GPIO4 and GPIO20 generates no pulses. Inverted colours →
  comment out `DISPLAY_ST7789_INVERT`. Readability of the fonts at 1.3": with
  240×240 the 4×6 fonts are tiny; the default is `FONT_8X13`. Also the
  refresh speed with many
  colours.
- **SPI shared between two tasks**: SD card (emulator task) and display
  ("display" task) are serialised by the core's mutex on SPI transactions;
  each display page holds the bus ~0.3 ms. To check: no SD errors with the
  display updating continuously (e.g. long `DIR`s or `PIP` of large files).
  So far, with the Nokia, BENCH reads the data back correctly.
- **Display reset on GPIO9**: open-drain pulse at start-up; if the PCB has no
  pull-up on RST the internal pull-up remains. If the display does not start,
  check the RST level with a meter.
- **Joystick**: the C3's ADC at 12 dB saturates towards 2.9 V, so one side of
  the axis reaches full scale before the other (the 1000 threshold is reached
  anyway); the centre is measured at start-up (do not touch the lever during
  boot; if the measured centre is absurd, 2048 is used). Checked in phase 3:
  no spurious steps with the WiFi on.
- **GPIO2 (SW) is a strapping pin**: button pressed at power-on = abnormal
  boot.
- **Display CPU load**: at most 20 frames/s, only when something changes
  (plus the cursor blink every 0.5 s); with continuous output it slows the
  emulation down a little.
- **Special keys**: arrows, function keys, Alt, UTF-8 encodings arrive as byte
  sequences; CP/M programs that expect something else misread them.
- **Real telnet throughput/latency** (1436 B buffer, 20 ms flush, Nagle off).
- **Steady-state heap** (see §9) and fragmentation after many reconnections.
- **Security**: by choice, telnet and HTTP have no password (trusted local
  network): anyone on the LAN can take the CP/M session and (unless
  `DISABLE_HTTP`) read the whole SD card. The only password is the WiFi's, in
  `config.ini` on the SD card and/or in `wifi_secrets.h`.
- **HTTP server**: real behaviour with browsers (pre-emptive connections,
  interrupted downloads), the switch from HTTP to the waiting telnet client,
  response times while CP/M runs programs.
- Boot time: upstream's Z80 clock estimate takes a few seconds on the C3.
- **WiFi modem** (phase 7): real transfer speed on the board (phase 7 test 5,
  not done yet); WTERM waiting for data by polling the ports non-stop (it
  runs in the emulator task like any computing program, see the first point);
  `^\` through telnet clients other than Linux's. `AT&W` and `AT&Z` briefly
  ask the heap for about 9 KB (old and new `modem.ini`): with the heap at the
  minimum seen in phase 3 (22 KB) they fit; if it is missing they answer
  `ERROR` and the log says `not saved (no memory)`.

---

## 13. LCD and joystick

The CP/M screen (80×24) is kept in RAM (`vterm[24][80]` plus the cell colours
and `cursorX`/`cursorY`, in `vterm_core.h`) and updated by every output
character, with or without a telnet client. The display shows a window of
it; the joystick moves it.

![Preview](display_preview.png)

*Preview generated on the PC by the firmware's drawing code, with U8g2's real
fonts and drivers (`make -C tests/display preview U8G2_SRC=…/U8g2/src`). It is
shown without rotation. The ST7789 images go through the same `u8g2_canvas.h`
as the firmware, with the SPI transfer replaced by writing into a picture of
the panel.*

### Configuration (`RunCPM/hardware/esp32/esp32_c3_supermini.h`)

**Your own display: `RunCPM/hardware/esp32/my_display.h`.** If this file
exists, the board file reads it before its display settings and every
`#define` in it wins: display type, fonts, SPI clock, offsets, colours,
rotation. Updates never contain it (it is also in `.gitignore`), so the
display chosen there does not go back to the Nokia when new files arrive.
Start from `my_display.h.example` in the same folder. Without `my_display.h`
and without a type in the board file there is no display (telnet only). The boot log says where
the display was chosen: `Display: ST7789 240x240, …, settings from
my_display.h` (or `the board file`). Choosing the type in both places is
fine if it is the same; two different types stop the build with an error.
The table below lists every setting; in the board file they are defaults
(`#ifndef`), so `my_display.h` can change them without editing it.

| `#define` | Default | Effect |
|---|---|---|
| `DISPLAY_CONSOLE` | set by the board file | on when a `DISPLAY_TYPE_…` is chosen: console on the LCD with the joystick. With no type chosen (in `my_display.h` or the board file) the firmware has no display: the console is telnet only, display and joystick not touched: GPIO0, 1, 2, 9, 20 and 21 stay as at reset; the log says `Display: none (no DISPLAY_TYPE_ chosen), console on telnet only` |
| `DISPLAY_TYPE_5110` | commented out | on: Nokia 5110 84×48 (`U8G2_PCD8544_84X48_F_4W_HW_SPI`). At most one `DISPLAY_TYPE_…`: two = compile error, none = no display |
| `DISPLAY_TYPE_12864` | commented out | on: 128×64 ST7565/ST7567 on the same CS/DC/RST pins, hardware SPI |
| `DISPLAY_TYPE_OLED_I2C` | commented out | on: 128×64 I2C OLED, SDA→GPIO20, SCL→GPIO21 (§3) |
| `DISPLAY_TYPE_ST7789` | commented out | on: 240×240 IPS ST7789 without CS, wired as in §3 |
| `DISPLAY_TYPE_ST7735` | commented out | on: 128×128 TFT ST7735S with CS, on the Nokia's pins (§3). Not yet tried on the board (the author's module turned out to be an ILI9163C) |
| `DISPLAY_TYPE_ILI9163` | commented out | on: 128×128 TFT ILI9163C with CS, same pins and look as the ST7735 (§3); **works on the board** |
| `DISPLAY_OLED_DRIVER` | `U8G2_SSD1306_128X64_NONAME_F_HW_I2C` | OLED: U8g2 constructor; `U8G2_SH1106_128X64_NONAME_F_HW_I2C` if the picture is shifted by 2 columns or garbled |
| `DISPLAY_OLED_I2C_ADDRESS`, `DISPLAY_OLED_I2C_KHZ`, `DISPLAY_OLED_CONTRAST` | 0x78, 400, 128 | OLED: I2C address (8-bit form, as printed), I2C clock (800–1000 often works), brightness at boot (`contrast` in `config.ini` takes precedence) |
| `DISPLAY_12864_DRIVER` | `U8G2_ST7565_ERC12864_ALT_F_4W_HW_SPI` | U8g2 constructor of the 128×64; alternatives in the file |
| `DISPLAY_12864_CONTRAST` | 40 | `u8g2.setContrast()` of the 128×64 (0–255); `contrast` in `config.ini` takes precedence (§4) |
| `DISPLAY_5110_CONTRAST` | commented out | the Nokia's contrast; if not defined U8g2's stays (128); `contrast` in `config.ini` takes precedence |
| `DISPLAY_TFT_PAGE_ROWS` | 4 | colour displays: height of the drawing page in tile rows of 8 pixels (page mode: on the ST7789 a 960-byte buffer and 8 passes per frame, on the ST7735 512 bytes and 4 passes); 30 (ST7789) or 16 (ST7735) = the whole frame in one buffer. The panel is always drawn at its 240×240: the old `DISPLAY_ST7789_SCALE_n` are gone (a warning says so), the size of the characters comes from the font |
| `DISPLAY_ST7789_SPI_MHZ` | 27 | ST7789: SPI clock (it goes through the GPIO matrix; 40 may work with short wires) |
| `DISPLAY_ST7735_SPI_MHZ` | 15 | ST7735: SPI clock (the ST7735S is rated 15 MHz; 20–27 often works) |
| `DISPLAY_ST7735_X_OFFSET`, `DISPLAY_ST7735_Y_OFFSET` | 2, 1 | ST7735: where the 128×128 picture sits in the controller's 132×162 memory; a strip of random pixels at one edge means other values (X 0–4, Y 0–32; common 2/1, 2/3, 0/32) |
| `DISPLAY_ILI9163_SPI_MHZ` | 15 | ILI9163C: SPI clock |
| `DISPLAY_ILI9163_X_OFFSET`, `DISPLAY_ILI9163_Y_OFFSET` | 0, 32 | ILI9163C: where the 128×128 picture sits in the controller's 128×160 memory (rows 32–159 on the usual modules); a strip of random pixels at the top or bottom: try Y 0 |
| `DISPLAY_ILI9163_RGB`, `DISPLAY_ILI9163_INVERT` | commented out | ILI9163C: red and blue swapped (BGR is the default); black shown white. The ILI9163C keeps its own power-on settings: only colour format, gamma curve 3 and memory order are set |
| `DISPLAY_ST7735_RGB`, `DISPLAY_ST7735_INVERT` | commented out | ST7735: red and blue swapped (most modules are BGR, the default); black shown white (IPS versions) |
| `DISPLAY_TFT_FG`, `DISPLAY_TFT_BG` | `0x07E0`, `0x0000` | colour displays (ST7789, ST7735, ILI9163): default text and background colours in RGB565, one of each. The file has ready green `0x07E0`, amber `0xFD20`, white `0xFFFF`, light blue `0x5D1F` text and black `0x0000` or dark blue `0x0010` background; any RGB565 value works |
| `DISPLAY_TFT_FG_BOLD` | commented out | colour displays: colour of bold text in the default colour (`ESC [ 1 m`, used by TE and Turbo Pascal). Not defined: white, or bright yellow if `FG` is white |
| `DISPLAY_ST7789_INVERT` | on | ST7789: colour inversion, needed on IPS panels; comment it out if black comes out white |
| `DISPLAY_TFT_NO_COLOURS` | commented out | colour displays: on = no ANSI colours, everything in `FG`/`BG` and cells with a background in negative, as on the monochrome displays. Board files written before the ST7735 used `DISPLAY_ST7789_FG`, `_BG`, `_FG_BOLD`, `_NO_COLOURS`, `_PAGE_ROWS`: still understood |
| `DISPLAY_ROTATE_90/_180/_270` | **none** (0°) | at most one (two = error); none = 0°, the right way up on this PCB (checked in phase 2). `_90` and `_270` only with the square colour displays (ST7789, ST7735), otherwise a compile error. `rotation` in `config.ini` takes precedence (§4); the joystick stays as on the PCB (`JOY_FOLLOWS_ROTATION` in `my_display.h`: the lever turns with the display, for a board held upside down) |
| `DISPLAY_5110_FONT`, `DISPLAY_12864_FONT`, `DISPLAY_OLED_FONT`, `DISPLAY_ST7789_FONT`, `DISPLAY_ST7735_FONT`, `DISPLAY_ILI9163_FONT` | `FONT_SMALL` (ST7789: `FONT_8X13`, ST7735 and ILI9163: `FONT_LARGE`) | console font **of each display type**, in its own block of the board file: changing the display type keeps a font that suits it. Values: `FONT_TINY`, `FONT_SMALL`, `FONT_MEDIUM`, `FONT_LARGE`, `FONT_6X13`, `FONT_8X13`, `FONT_8X16`, `FONT_9X15`, `FONT_10X20` (anything else = compile error). The larger ones are meant for the colour displays: one table in the board file lists, for every font, the characters (columns × rows) it shows on each display. An old board file with one `CONSOLE_FONT_…` still works: that font for every display |
| `DISPLAY_FOLLOW_CURSOR` | **on** | the window follows the cursor from boot (cursor on the window's last row). Commented out: it starts at (0,0) and does not follow it until a click. In both cases the lever stops the following and the click toggles it (§13) |
| `DISPLAY_OVERVIEW` | commented out | overview **in reserve**, 128×64, OLED and ST7789 (with the Nokia: compile error): long press = overview, short press = toggle, on release. Without it: each press, short or long, toggles at once |
| `JOY_SWAP_XY` | **on** | swaps the axes (module rotated by 90°/270°); needed on this PCB (checked in phase 2: without it, right moved the view up) |
| `JOY_INVERT_X` | **on** | inverts right/left, applied after the swap |
| `JOY_INVERT_Y` | commented out | inverts up/down |
| `JOY_THRESHOLD`, `JOY_RELEASE` | 1000, 800 | offset from the centre (on 0–4095) that counts as a move, and below which the lever is back at rest |
| `DISPLAY_SPI_MHZ` | 4 | SPI clock of the Nokia / 128×64 |

Optional (default values in `display_term.h`): `JOY_FAST` 1600,
`JOY_REPEAT_DELAY_MS` 300, `JOY_REPEAT_MS` 120, `JOY_REPEAT_FAST_MS` 40,
`JOY_DEBOUNCE_MS` 30, `DISPLAY_FRAME_MS` 50, `DISPLAY_BLINK_MS` 500.

`VIEW_COLS` and `VIEW_ROWS` are computed by dividing the resolution by the
font cell:

| Font (`DISPLAY_…_FONT`) | Cell | Nokia 84×48 | 128×64, OLED | ST7735, ILI9163 128×128 | ST7789 240×240 |
|---|---|---|---|---|---|
| `FONT_TINY` (`u8g2_font_tom_thumb_4x6_tf`) | 4×6 | 21×8 | 32×10 | 32×21 | 60×24 |
| `FONT_SMALL` (`u8g2_font_4x6_tf`) | 4×6 | 21×8 | 32×10 | 32×21 | 60×24 |
| `FONT_MEDIUM` (`u8g2_font_5x7_tf`) | 5×8 | 16×6 | 25×8 | 25×16 | 48×24 |
| `FONT_LARGE` (`u8g2_font_6x10_tf`) | 6×10 | 14×4 | 21×6 | **21×12** | 40×24 |
| `FONT_6X13` (`u8g2_font_6x13_tf`, X11) | 6×13 | 14×3 | 21×4 | 21×9 | **40×18** |
| `FONT_8X13` (`u8g2_font_8x13_tf`, X11, xterm's) | 8×13 | 10×3 | 16×4 | 16×9 | **30×18** |
| `FONT_8X16` (`u8g2_font_spleen8x16_mf`, Spleen) | 8×16 | 10×3 | 16×4 | 16×8 | **30×15** |
| `FONT_9X15` (`u8g2_font_9x15_tf`, X11) | 9×15 | 9×3 | 14×4 | 14×8 | **26×16** |
| `FONT_10X20` (`u8g2_font_10x20_tf`, X11) | 10×20 | 8×2 | 12×3 | 12×6 | **24×12** |

On the ST7789 all 24 rows fit with the small fonts, but they are tiny; the
default `FONT_8X13` (30×18) is sharp and readable. The preview
`make -C tests/display preview` writes `preview_fonts.png` with the
comparison. All the fonts have the accented letters, and the top of each cell
is the top of its tallest glyph, so accented capitals stay inside the cell.

### Normal mode (all displays)

- At start-up the window starts at `viewX = 0`, `viewY = 0` (top-left corner).
- With `DISPLAY_FOLLOW_CURSOR` (default) the window **follows the cursor** from
  boot: vertically the cursor is on the window's last row (while the output is
  short the first rows stay visible), horizontally the window is as far left as
  possible while keeping the cursor visible (column 0 while the cursor is
  within the first `VIEW_COLS` columns). It does not depend on where the window
  was: after a move to the right with the lever, pressing the button brings
  back the whole prompt.
- **Lever** while following the cursor: it stops following it and the window
  starts from where it is (log `Display: joystick used, the window no longer
  follows the cursor`).
- **Pressing** the button, short or long, the same on all displays (it acts at
  once, on the press):
  - window in a position chosen with the joystick → it follows the cursor, and
    the position is remembered (`Display: button, the window follows the
    cursor`);
  - window following the cursor → back to the remembered position (`… the
    window is back where you left it`), or it stays where it is if there is
    none, as after boot (`… the window stays here`).

  You look back with the lever, a click brings you to the prompt, another
  click goes back to where you were looking. If the lever is moved while
  following the cursor, the remembered position is lost and the new one
  counts.
- The joystick moves the window by one cell per step, within `0 … 80 −
  VIEW_COLS` and `0 … 24 − VIEW_ROWS`. First step at once, then repetition
  after 300 ms every 120 ms, every 40 ms with the lever fully over.
- Blinking block cursor (XOR, the character underneath stays readable),
  visible when it falls inside the window. Without `DISPLAY_FOLLOW_CURSOR`, or
  after using the joystick, the window does not follow the cursor: after
  `DIR` or a scroll, bring it down with the joystick.

### Overview mode (in reserve: `DISPLAY_OVERVIEW`, 128×64, OLED and ST7789)

Not on by default: the author considers it useless on such small displays (the
joystick goes across the screen in a moment). The code remains; with
`DISPLAY_OVERVIEW`:

- **Long press** (0.8 s, `JOY_LONG_PRESS_MS`): the whole 80×24 screen drawn on
  80×48 pixels in the middle of the display (1×2 px per character: 2 pixels
  for capitals, digits and dense symbols, 1 lower pixel for lower case and
  light punctuation, 0 for spaces), with a frame around it and a `VIEW_COLS ×
  VIEW_ROWS` rectangle (at 1×2 scale) drawn in XOR. The cursor is a blinking
  1×2 mark. If the display has room the map is enlarged: on the ST7789 with
  it is 160×96 pixels (2×4 per character).
- The joystick moves the rectangle over the whole 80×24.
- Any press: back to normal mode with the window at the rectangle's position.
- The short press toggles cursor/position as above, but on release (needed to
  tell it apart from the long one).
- With the Nokia 5110 the map does not fit: `DISPLAY_OVERVIEW` gives a compile
  error.

### Terminal sequences understood

Controls `BS`, `TAB` (every 8), `LF`, `CR`, `SO`/`SI`; ADM-3A `^K` up, `^L`
right, `^Z` clear and home, `^^` home, `ESC = row+32 col+32`; VT100/ANSI (those
of BBSes and of ANSI.SYS):

| Sequence | Effect |
|---|---|
| `ESC[n A/B/C/D`, `ESC[n a/e` | cursor up/down/right/left; `a`/`e` = right/down |
| `ESC[n E/F` | start of the line n below / above |
| `ESC[r;c H/f`, `ESC[n G` or `` ESC[n ` ``, `ESC[n d` | absolute position, column, row |
| `ESC[n I/Z` | tabs forward / backward |
| `ESC[n J` (0, 1, 2, 3), `ESC[n K` (0, 1, 2), `ESC[n X` | erase screen, line, n characters |
| `ESC[n L/M`, `ESC[n @/P` | insert/delete lines, characters |
| `ESC[n S/T` | scroll the screen (or the region) up / down |
| `ESC[top;bottom r` | scrolling region (animations, status lines): LF, `ESC D/M`, `L/M`, `S/T` move only those rows |
| `ESC[n b` | repeats the last character n times (BBS lines and frames) |
| `ESC[s`/`ESC[u`, `ESC 7`/`ESC 8` | save/restore the cursor (`ESC 7/8` also colours and graphics set) |
| `ESC[…m` | colours, see below |
| `ESC ( 0`, `ESC ) 0`, `ESC ( B` | VT100 graphics set (ZMC's frames), drawn like the CP437 frames |
| `ESC D/M/E/c` | index, reverse index, next line, reset |

Modes (`ESC[?…h/l`) and the other private sequences are understood and
ignored, leaving nothing on the screen; so are the `ESC P`, `ESC ]`, `ESC _`,
`ESC ^`, `ESC X` strings up to `ESC \` or BEL (window title, SyncTERM
queries), sequences with intermediates (`ESC # 8`, `ESC SP F`, …) and `ESC =`
followed by another `ESC` (VT100 keypad). Deferred wrap as on the VT100.
`^K`/`^L` follow the ADM-3A (on the VT100 they would be LF) and `ESC =` is the
ADM-3A cursor address.

Colours (`ESC[…m`): each cell remembers its text and background. Understood:
0 (reset), 1/22 (bold = bright colour), 7/27 (reverse), 30–37/90–97 and 39
(text), 40–47/100–107 and 49 (background; 100–107 as 40–47), 38;5;n and
48;5;n (256 colours) and 38;2;r;g;b and 48;2;r;g;b (RGB), mapped to the
nearest of the 16 colours (the background to the 8 dark ones). Underline,
blink and the like are ignored. Erasing uses the current background.
- **Nokia 5110, 128×64 and OLED**: cells with a background (reverse video too: menu
  bars, ZMC's and TE's selections, ANSI pictures) are in **negative**; bold
  and text colours do not show. A character in the same colour as its
  background is not drawn, as on a colour terminal.
- **ST7789, ST7735 and ILI9163**: the real colours (the 16 of the PC palette); text in
  the default colour stays `DISPLAY_TFT_FG` (bold in it: `DISPLAY_TFT_FG_BOLD`,
  by default white, so TE's keys and Turbo Pascal's highlights show) and
  black is `DISPLAY_TFT_BG`. The overview stays in one colour. With
  `DISPLAY_TFT_NO_COLOURS` they behave like the monochrome displays.

Bytes 80h–FFh (8-bit programs like WTERM, usually BBSes) are the IBM PC code
page 437: accented letters come from the font, frames (single and double) are
drawn as single lines, blocks and half blocks solid, shades as dot patterns.
Preview: `make -C tests/display preview` also writes `preview_cp437.png` and
`preview_colours.png` (negative on the monochrome displays, colours on the
ST7789 in all four rotations).

### How it works

- `boardEarlyInit()` deselects the SD card and the display, starts SPI, gives
  the open-drain reset pulse on GPIO9, initialises U8g2 and the joystick
  (centre measurement: do not touch the lever at start-up) and creates the
  "display" task (priority 1, like the emulator). So the boot messages appear
  on the display too.
- The task reads the joystick every 10 ms, copies the virtual screen (text
  and colours) under a very short spinlock and redraws only if something
  changed (at most 20 times/s, plus the cursor blink).
- The SD card stays used by the emulator task only. SD card and display share
  the SPI bus: the core holds a mutex between `beginTransaction()` and
  `endTransaction()`, and both SdFat (`SHARED_SPI`) and U8g2 move their own CS
  inside the transaction, so the transfers never overlap.
- ST7789, ST7735 and ILI9163 (`display_st7789.h`, `u8g2_canvas.h`): U8g2 has no colour driver, so
  it draws on a monochrome buffer of the logical size (e.g. 120×120) with a
  "fake display" that passes the tile rows to a function: this converts them
  to RGB565 and sends them to the panel. It draws in U8g2's page mode: the
  same drawing runs once per page of `DISPLAY_TFT_PAGE_ROWS` tile rows and
  U8g2 keeps only what falls in it, so the buffer is 960 bytes instead of the
  7.2 KB of a full 240×240 frame (on the PC: the same picture pixel for pixel,
  about 10% more drawing time). The colour
  of each pixel comes from the cell it belongs to (`display_colour.h`: from
  the panel pixel back to the logical pixel, that is before U8g2's rotation,
  and from there to the window's cell); lit pixels = text colour, others =
  background. A hash of each tile row already on the panel (not a full copy:
  7.2 KB) skips the rows that did not change, unless the
  colours of their cells changed. The SPI clock
  goes to GPIO20 only inside the transaction (see §3), so the SPI mutex
  protects this display too.
- BDOS hook 232 (`esp32bdos()` in the board file): still empty and reserved.
- Flash space: see §5 "Partitions".

---

## 14. WiFi modem and WTERM

An **emulated Hayes modem** on four Z80 I/O ports: CP/M communication programs
see it as a serial port with a modem attached, and "dial" over WiFi to BBSes
and telnet computers (or raw TCP). The communication program included is
**WTERM** (`A:WTERM.COM`, guide in `esp32c3/wterm/README.md`): terminal,
phonebook, XMODEM/XMODEM-1K/YMODEM, capture, scripts.

On by default: `#define WIFI_MODEM` in
`RunCPM/hardware/esp32/esp32_c3_supermini.h` (commented out = no modem). It
uses the console's WiFi: no extra configuration.

### Ports (base `MODEM_PORT_BASE`, default 10h)

| Port | IN | OUT |
|---|---|---|
| 10h | status, like a 6850: bit 0 = byte to read, bit 1 = can write, bit 2 = no carrier, bit 3 = no CTS | control: ignored (the 6850 reset that programs send does no harm) |
| 11h | received data | data to send |
| 12h | lines: bit 7 = modem present (always 1), bit 0 = carrier (connected), bit 1 = on line (data mode), bit 2 = dialling | bit 0 = DTR: writing 0 hangs up |
| 13h | hundredths-of-a-second counter (8 bits, wraps around) | — |

Ports 10h–13h are free in RunCPM (FFh stays the BIOS's). Another program
(QTERM, IMP, MEX…) works if it is given an overlay for these ports: that was
neither done nor tried.

### AT commands

Several commands in one line (`ATE0V1`), upper or lower case.

| Command | What it does |
|---|---|
| `ATDhost[:port]` | dial (TCP, port 23 if missing); `ATDT`/`ATDP` the same |
| `ATDSn`, `ATDn` | dial phonebook entry n (1–20) |
| `ATH` | hang up |
| `ATO` | back on line after `+++` |
| `+++` | with a second of silence before and after (S12): back to commands, the connection stays |
| `ATZ` | reads `modem.ini` again |
| `AT&F` | factory settings |
| `AT&W` | saves the settings in `modem.ini` |
| `AT&V` | settings and phonebook |
| `AT&Zn=host[:port][,name]` | saves entry n (written to `modem.ini` at once); `AT&Zn=` deletes it |
| `AT&Z?`, `AT&Zn?` | lists the phonebook, one entry |
| `ATEn`, `ATVn`, `ATQn` | echo, word (1) or numeric (0) answers, no answers |
| `ATNETn` | telnet protocol (1, default) or raw bytes (0) |
| `ATS7=n`, `ATS12=n`, `ATSn?` | seconds to wait for the connection (30); silence for `+++` in 1/50 s (50) |
| `ATI0`, `ATI1` | name and version; WiFi status (network, IP, signal) and connection |
| `A/` | repeats the last command |
| `ATL`, `ATM`, `ATX`, `ATB`, `ATC`, `ATP`, `ATT` | accepted and ignored (speaker, line type…) |

ANSI BBSes draw their frames with the characters of the IBM PC code page 437
(bytes 80h–FFh). WTERM lets them through (BDOS 230: normally RunCPM clears bit
7 of console output); the telnet console sends them to the client as UTF-8 and
turns the accented letters typed on the keyboard into CP437 (`TELNET_UTF8`,
default; `RunCPM/cp437.h`), so they look right in any current terminal with no
settings; the display draws them (§13).

Answers: `OK`, `CONNECT`, `NO CARRIER`, `ERROR`, `NO DIALTONE` (WiFi down),
`BUSY` (connection refused), `NO ANSWER` (unknown name or no answer within S7
seconds); with `ATV0`: 0, 1, 3, 4, 6, 7, 8. A key during dialling cancels it.
Outgoing calls only: no answering of calls (`ATA`, `S0`).

With the telnet protocol the modem answers the server's negotiations (it
accepts ECHO, SGA, BINARY; it declares the terminal type `ttype` and 80×24),
doubles outgoing FFh bytes and removes incoming telnet commands: programs get
only the data, so XMODEM and YMODEM pass intact. CR and LF are not touched.

### `modem.ini`

In the root of the SD card, next to `config.ini` (which stays for the network
and the display). It holds settings and phonebook; the modem creates it at the
first `AT&W` or `AT&Z` (or when an entry is added from WTERM's phonebook), and
rewrites it changing only its own lines: comments and lines added by hand
stay. It can also be written from the PC: commented example in
`modem-example.ini`, copied to the SD card by `prepare_sd.sh`.

```
[settings]
echo = 1
verbose = 1
quiet = 0
telnet = 1
s7 = 30
s12 = 50
ttype = ANSI

[phonebook]
1 = bbs.example.com:23, Example BBS
```

A wrong line is reported on the serial log (`modem: modem.ini line N: …`) and
skipped. It cannot be reached from CP/M or from the browser.

### Log

On the serial port, with the `modem:` prefix: reading `modem.ini`, dialling,
connection (with the address), end of the connection and why, saves. A
call that does not connect says why, with the socket's error code and the
time it took, for example `modem: call to vert.synchro.net:23: failed after
120 ms (error 113: Software caused connection abort)` or `name not found (DNS
lookup error 202)`: `failed` means the name was found but the TCP connection
to it was not made (network, router, firewall), `name not found` a DNS
problem, `refused` a closed port (`BUSY`), `no answer in time (S7)` no reply
at all. The error texts cost about 3.5 KB of flash. Seen on a second board
(`failed`, while telnet to the board worked): the router still applied the
"no Internet access" rule of the device that had had the same IP address
before; check the router's per-device Internet access when an address is
reused.

**Memory during a call.** The service task watches the free heap while a
call is up (every 10 ms at most, and at once after a failed allocation) and
reads what lwIP holds for each TCP connection, under lwIP's core lock. Lines
(each connection on its own line, `port local <-> remote`: 23 on the left is
the telnet client of the PC, 23 on the right the BBS):

```
net: low memory during the modem call: free heap N (largest block L), modem buffer R, telnet output O, n TCP connections
net:   port 23 <-> 51234 established: unread U, send queue Q pbufs (X unsent, Y unacked bytes), out of order Z (B bytes), refused F, window W
net: right after a failed allocation of 2312 bytes: …
net: lowest free heap of the modem call, after T s (lowest since boot M): …
```

"unread": received, not yet read by the program; "send queue": waiting to
be sent or acknowledged by the other side; "out of order": segments that
arrived after a lost one; "refused": data lwIP could not hand to the socket.
The "low memory" line comes at 16, 8 and 4 KB, so it is there even if the
board then stops; the "failed allocation" picture at most every 5 s. If
these numbers are small while the heap is low, the memory is held before
lwIP (packets waiting for the network task, WiFi driver).

### How it works

- `RunCPM/modem_core.h`: the modem (commands, phonebook, telnet filter, `+++`,
  2 KB receive and 1.1 KB transmit buffers), in plain C++: network, files and
  time come from outside. Tested on the PC with a fake network and SD card
  (`tests/modem/`).
- `RunCPM/modem_net.h`: the TCP connection with lwIP sockets, non-blocking
  (the same code on the PC). An attempt with lwIP's netconn interface
  (packets copied at once, TCP window given back by hand) did not lower the
  memory peak of the calls and crashed when the BBS closed with the heap
  nearly empty: removed (OPEN_POINTS 11).
- `RunCPM/modem_port.h`: the ESP32 glue (WiFi, SdFat, log) and the functions
  called by `_HardwareIn`/`_HardwareOut` (`abstraction_arduino.h`).
- Everything runs in the emulator task, at each port access (the socket is
  polled at most once per millisecond): no extra task, and the SD card is used
  by the same task as always. Only the memory diagnostics of the call run in
  the telnet service task.
- On the PC: `make posix MODEM=1 build` gives a RunCPM with the same modem
  (`RunCPM/modem_posix.cpp`), used by `tests/posix/run_modem.py` to test WTERM
  against a test BBS.
- On the PC: `make posix SOUND=1 build` adds the speaker ports
  (`RunCPM/sound_posix.cpp`): the notes go to the file named by
  `RUNCPM_SOUND_LOG`; `tests/posix/run_sound.py` checks `BEEP.COM` and
  `MELODY.BAS` with it.

---

## 15. Speaker

A speaker on **GPIO10** (`SPEAKER_PIN` in the board file or in
`my_display.h`; `-1` = none): the console's BEL (07h) gives a short beep, and
CP/M programs play notes through six Z80 ports, from any language, with
a volume set in software, and an emulated YM2149 sound chip (three voices,
noise, envelope) answers on the MSX ports A0h–A2h.

**Wiring.** A **passive** piezo buzzer: GPIO10 → 100 Ω → piezo → GND
(shrill, weak on low notes, fine for beeps). An 8 Ω speaker sounds much
better and needs a transistor, on 5V (the 3V3 also feeds the chip and the
WiFi: current pulses there can disturb them):

```
5V ──┬────────────┬──────────┐
     │          1N4148     33 Ω 1/2 W (22 Ω = louder; or 22 Ω fixed
   100 µF      (cathode      │          + 100 Ω pot for a knob)
  (+ to 5V)     to 5V)   speaker 8 Ω
     │            │          │
    GND           └──────────┤
                             │ collector
GPIO10 ── 470 Ω ── base   BC337 (800 mA; a BC237/BC547 is 100 mA: 56 Ω then)
                             │ emitter
                            GND
```

No capacitor in series with the speaker: in silence GPIO10 is low and the
transistor off, so no direct current flows.

The author's board has the BC337 with **1 kΩ** on the base and **68 Ω** in
series, on **3V3**: it works, quieter. On 3V3 the peak current is about
(3.3 − 0.2) / (R + 8 Ω): 41 mA with 68 Ω, 135 mA with 15 Ω (about +10 dB,
calculated). With 15 Ω on 3V3: a 1/2 W resistor, 220–470 µF + 100 nF near
the transistor, and the log watched for brownout resets and SD errors.
5V instead of 3V3 with the same 68 Ω gives only about +4 dB. An *active* buzzer (one fixed
tone) does not play notes.

**Ports** (base `SOUND_PORT_BASE`, 14h, after the modem's 10h–13h). Four
voices, each with its own queue: voice 0 is the beeper (a square wave: BEL,
`BEEP.COM`, `MELODY.BAS`, `PLAY.BAS`), voices 1–3 play on channels A–C of the
emulated YM2149 (below). Port 19h selects the voice the other ports work on.

| Port | OUT | IN |
|---|---|---|
| 14h | frequency in Hz, low byte (kept until changed) | the frequency set, low byte |
| 15h | frequency in Hz, high byte | high byte |
| 16h | duration in 1/100 s (1–255): **queues a note** on the selected voice, with the frequency set (20–20000 Hz; 0 or under 20 = a pause) | free places in that voice's queue (0–63) |
| 17h | any value: stop at once, every queue emptied, every voice silent | 1 while any voice plays or has notes waiting, else 0 |
| 18h | **volume** of the selected voice for the notes queued from now on: voice 0 0–255 (255 the default), voices 1–3 0–15 (15 the default) or 16 = the YM2149 envelope, restarted at every note | the volume set |
| 19h | select the voice: 0 = beeper (the default), 1–3 = channels A–C; **80h = hold** (no note starts or ends), **81h = go on** | the voice, + 80h while held |

The beeper's volume narrows the wave: an amplitude of (volume / 255)²
(128 ≈ −12 dB, 64 ≈ −24 dB). The volume is taken when a note is queued:
a tune queued at one volume plays at that volume.

The notes are queued (63 per voice): a program queues a tune and goes on,
the speaker plays it in the background. A note written when the queue is
full is lost: read 16h first. The same frequency written twice in a row
sounds as one longer note. Each voice keeps its own running time, so three
voices fed with the same total length end on the same sample; to start them
together, fill the queues while held (`OUT 19h,80h` … `OUT 19h,81h`).

Examples, the A (440 Hz) for half a second:

```
MBASIC         OUT &H14,184: OUT &H15,1: OUT &H16,50     (volume: OUT &H18,128)
Turbo Pascal   Port[$14]:=184; Port[$15]:=1; Port[$16]:=50;
C              outp(0x14,184); outp(0x15,1); outp(0x16,50);
Assembler      LD A,184 / OUT (14H),A / LD A,1 / OUT (15H),A / LD A,50 / OUT (16H),A
```

On the SD card (`tools/sd/A0/`): **`BEEP.COM`** (`BEEP` = 1000 Hz for 0.1 s,
`BEEP 440 50` = 440 Hz for 0.5 s, `BEEP 440 50 64` = the same at volume 64,
which stays; durations over 2.55 s in pieces; source
`BEEP.Z80`, `Z80ASM BEEP/F`) and **`MELODY.BAS`** (`MBASIC MELODY`: "Frère
Jacques", with a short gap between notes). Without a speaker in the
firmware `BEEP` says so.

**`PLAY.BAS`** (`MBASIC PLAY`) plays **music strings** in the style of
GW-BASIC's `PLAY`, from a text file (asked for at the start: any number of
lines) or, with Enter, the example in its DATA lines (Beethoven's Ode to
Joy). Notes `C D E F G A B`, then `#` or `+` (sharp) or `-` (flat), a length
(`1` whole, `2` half, `4` quarter, `8`, `16`, …) and dots; `R` or `P` = rest;
`On` = octave (4 = the middle one, A4 = 440 Hz), `<` `>` = an octave down /
up; `Ln` = default length; `Tn` = tempo in quarters per minute; `Vn` =
volume 0–255. Upper or lower case, spaces ignored. Example:

```
T120 L4 O4 E E F G G F E D C C D E E. D8 D2
```

**From a MIDI file:** `tools/midi2play.py` (Python 3 on the PC, no other
module) converts a standard MIDI file into a music file for `PLAY.BAS`:

```sh
python3 tools/midi2play.py --list song.mid          # channels and their notes
python3 tools/midi2play.py song.mid SONG.TXT        # then SONG.TXT on the SD
python3 tools/midi2play.py --channel 2 --transpose -12 song.mid SONG.TXT
```

The speaker plays one note at a time: one channel is taken (by default the
one with the most notes, drums left out) and, where several notes sound
together, the highest one. Lengths are rounded to those PLAY knows (whole
to 1/64, dotted or not), long rests split; the tempo is the file's
(`--tempo` to change it). Tested on the PC with MIDI files built by the
test (`tests/tools/test_midi2play.py`) and, through the posix build,
converted and played by `PLAY.BAS`.

**BEL.** Every BEL on the console (programs, BBSes through WTERM) gives a
1000 Hz beep of 0.1 s (`SOUND_BELL_HZ`, `SOUND_BELL_CS`; `SOUND_BELL_HZ 0`
= no beep); a burst of BELs is one beep. The telnet client still receives
the BEL too.

**YM2149 / AY-3-8910.** The sound chip of the MSX, the ZX Spectrum 128 and
the Amstrad CPC, emulated: three tone channels, one noise generator, a
mixer and an envelope, on the **MSX ports**: `OUT A0h` = register number,
`OUT A1h` = write it, `IN A2h` = read it. Clock 1 789 773 Hz, as on MSX.

| Register | |
|---|---|
| R0/R1, R2/R3, R4/R5 | tone period of A, B, C (12 bit): f = 1789773 / (16 × P); 440 Hz = 254 |
| R6 | noise period (5 bit) |
| R7 | mixer, 1 = off: bits 0–2 tone A–C, bits 3–5 noise A–C (MSX programs keep bit 7 = 1, bit 6 = 0: B8h = three tones, no noise) |
| R8–R10 | volume of A–C, 0–15 (logarithmic, 1.5 dB steps on 32 levels as on the YM2149); bit 4 (16) = follow the envelope |
| R11/R12 | envelope period (16 bit): one ramp lasts 256 × P / 1789773 s |
| R13 | envelope shape 0–15 (8 = saw down, 10 = triangle, 12 = saw up, 14 = triangle from the bottom, 0 = one decay, 13 = up and hold…); writing it restarts the envelope |
| R14/R15 | I/O ports: kept, not used |

The envelope is optional: with a fixed volume 0–15 the chip plays like a
plain three-voice synthesiser. Notes queued on voices 1–3 write the
registers themselves (tone period, tone on in R7, volume, envelope restart):
a program can use the queues, the registers, or both (noise and envelope
set on the registers, notes from the queues).

**How it sounds.** A timer interrupt computes 22 222 samples a second (the
four voices mixed) and writes each as the duty of a 10-bit PWM at 78 kHz
on GPIO10; the speaker and the transistor stage of the wiring above
average the 78 kHz away (no other part needed; a piezo works too, thinner).
After a quarter of a second of silence the timer stops: no CPU used while
nothing plays.

**DC guard.** The transistor stage has no capacitor, so a constant output
is direct current through the speaker and the 33 Ω resistor. The YM2149
allows it, as the real chip does: a channel left at a volume with its tone
and noise off gives a fixed level (all three at 15: the transistor always
on, about 120 mA, ~0.5 W in the 33 Ω). So a loud output (over 1/8 of full)
that stays within 1/64 of the same level for 50 ms is faded to 0 in 20 ms,
and back in 5 ms as soon as it moves. Sound always moves (the lowest PSG
tone, 27 Hz, changes every 18 ms; the beeper's lowest, 20 Hz, every 25 ms),
quiet levels are never touched. `SOUND_DC_GUARD_MS` (default 50; 0 = off). Not measured yet on the board: how much CPU the interrupt
takes while playing (estimated a few per cent).

**`PSGDEMO.BAS`** (`MBASIC PSGDEMO`): a chord on the registers, the envelope
shapes, shots and an explosion on the noise, a siren, then "Frère Jacques"
as a canon on the three queues with the envelope (voices held, then started
together).

**`PSGPLAY.COM`** (`PSGPLAY SONG` plays `SONG.PSG`; any key stops) plays
**.PSG files**, the YM2149 / AY-3-8910 register logs written by some MSX and
ZX Spectrum emulators: a 16-byte header (`PSG`, 1Ah, version, frame rate
from version 10 on, else 50 Hz), then per frame register/value pairs,
`FFh` = end of a frame, `FEh n` = n×4 frames of nothing, `FDh` = the end.
The file is read 128 bytes at a time, so its length has no limit. CP/M has
no timer: every frame is a pause of one frame on voice 0's queue (2/100 s at
50 Hz; at 60 Hz 1, 2, 2, … hundredths, so the speed is exact over time), and
the next frame's registers are written when that pause starts: the firmware
times it to the sample. The MSX clock is the emulator's own; Spectrum logs
(1.7734 MHz) play about 1 % (a sixth of a semitone) higher. Source
`PSGPLAY.Z80` (`Z80ASM PSGPLAY/F`). To try it: `PSGPLAY DEMO` (`DEMO.PSG`,
"Frère Jacques" as a canon on the three channels with a software envelope,
made by `tools/mkdemo_psg.py`). Tested on the PC with .PSG files built
by the test (header variants, 60 Hz, a file over many records); not yet on
the board with real music.

**On a Linux PC: `tools/psgplay`.** The same .PSG files played with the same
YM2149 emulation as the firmware (`RunCPM/sound_core.h`), to try them before
copying them to the SD:

```sh
g++ -O2 -o psgplay tools/psgplay/psgplay.cpp
./psgplay SONG.PSG                 # plays with aplay (package alsa-utils)
./psgplay -o SONG.WAV SONG.PSG     # or writes a WAV file
```

`-r 22050` changes the sample rate (default 44100); `-o -` writes the WAV to
standard output. The output passes a 10 Hz high-pass (as the sound card's
own capacitor would), the DC guard of the firmware is off. Tested by
`tests/tools/test_psgplay.py` (length, pitch, 60 Hz files, errors).

**`PLAY3.BAS`** (`MBASIC PLAY3`): music strings on **three voices** (channels
A–C), in the style of MSX-BASIC's `PLAY "a$","b$","c$"`, from a text file or,
with Enter, the example in its DATA lines (Frère Jacques as a canon). Each
line of the file starts with `A:`, `B:` or `C:` (no tag = `A:`); the lines of
a voice can be anywhere in the file. Per voice: the notes, lengths, dots,
rests, `O` `<` `>` `L` `T` of `PLAY.BAS` (any length number: `12` = an eighth
triplet), `Vn` volume 0–15, `Sn` envelope shape (the next notes follow the
envelope, until a `V`), `Mn` envelope period. Example:

```
A:T100 V13 O4 L4 C D E C C D E C
B:T100 V11 O4 L4 R1 C D E C
C:T100 V11 O3 L2 C G C G
```

The program reads the file three times at once (one file per voice, MBASIC's
default of 3 files), always feeds the voice whose queue reaches the least far
in time, and keeps each voice's running time exactly (lengths in 1/100 s
from the total, never rounded note by note), so the voices stay together to
the end; they start together (hold, filled, go).

From a MIDI file, three channels: `--voices` (one MIDI channel per voice; `L`
after the number = the lowest note, for a bass; `+N`/`-N` = transpose that
voice) and `--volumes` (default 14,11,13, chosen so that three voices at full
do not clip):

```sh
python3 tools/midi2play.py --list song.mid
python3 tools/midi2play.py --voices 16,11,7L+12 song.mid SONG3.TXT   # then MBASIC PLAY3, SONG3.TXT
```

For three voices the lengths are exact: start and end of every note on a grid
of 1/192 of a whole note, a note of an odd length written as a note and
rests (`E4 R192`), so nothing drifts (checked on the PC: every note of every
voice starts on the 1/100 s the MIDI file gives).

The log at boot: `sound: GPIO10, YM2149 on ports A0h-A2h, notes on 14h-19h,
22222 samples/s, BEL 1000 Hz`.

Files: `RunCPM/sound_core.h` (YM2149, queues and ports, plain C++, tested on
the PC in `tests/sound/`), `RunCPM/sound_port.h` (ESP32: gptimer interrupt,
LEDC PWM), `RunCPM/sound_posix.cpp` (PC build: notes and register writes to
a log).

## 16. User GPIOs

Two GPIOs of the SuperMini for CP/M programs, on Z80 ports (from any
language, like the speaker): **GPIO8** as an output and **GPIO3** as an
input, an output or an analog input. `USER_OUT_PIN` and `USER_IO_PIN` in the
board file or in `my_display.h` (`-1` = not offered; they must differ from
`SPEAKER_PIN`, the build stops otherwise).

| Port | OUT | IN |
|---|---|---|
| 1Ah | GPIO8: 0 = low, 1 = high | bit 0 = the level set, bit 1 = 1 while the disk activity shows on it |
| 1Bh | GPIO3 mode: 0 input, 1 input with pull-up, 2 input with pull-down, 3 output, 4 analog input (0–4095), 5 analog input in millivolts | the mode (FFh = never set) |
| 1Ch | GPIO3 level as an output, 0 or 1 (kept and applied when mode 3 is set: write it first, the pin starts at that level) | digital modes: the level, 0 or 1; analog modes: a new reading, its low byte |
| 1Dh | — | the high byte of the last analog reading (read 1Ch first) |

**GPIO8 is the board's blue LED** (active low: 0 = LED on), and it keeps
showing the disk activity: during each SD access it lights up, then it goes
back to the level the program set (off until a program writes). The two live
together; `disk_led = off` in `config.ini`, or the "Disk LED" form on the
home web page (saved in `config.ini`), unhooks it from the disk, so only the
program drives it. GPIO8 is a strapping pin: an external circuit on it must
not hold it low while the board is put into download mode (BOOT pressed at
reset); it carries the LED and its resistor to 3V3, so a load there sees
them too.

**GPIO3** is not touched until a program sets its mode (port 1Bh). The
internal pull-up and pull-down are about 45 kΩ. The analog input reads 0 to
about 2.5–3.3 V (ADC1, the ESP32-C3's default attenuation); mode 5 gives the
voltage in millivolts calibrated by the chip, mode 4 the raw value.
Inputs at 3.3 V at most: the ESP32-C3 is not 5 V tolerant.

Examples:

```
MBASIC        OUT &H1A,0                      GPIO8 low (LED on)
              OUT &H1B,1: PRINT INP(&H1C)     GPIO3 with pull-up, its level
              OUT &H1B,5: A=INP(&H1C): A=A+256*INP(&H1D): PRINT A;"mV"
Turbo Pascal  Port[$1C]:=1; Port[$1B]:=3;     GPIO3 output, high
C             outp(0x1A,1);                   GPIO8 high (LED off)
Assembler     LD A,3 / OUT (1BH),A / LD A,1 / OUT (1CH),A
```

On the SD card: **`GPIO.BAS`** (`MBASIC GPIO`) blinks the LED five times,
then reads GPIO3 with the pull-up and as an analog input. Files:
`RunCPM/userio_core.h` (the ports, plain C++, tested in `tests/userio/`),
`RunCPM/userio_port.h` (ESP32), `RunCPM/userio_posix.cpp` (PC build: pins
simulated, `RUNCPM_GPIO_LOG`, `RUNCPM_GPIO_IN`, `RUNCPM_GPIO_ADC`). Tested on
the PC (unit test, `GPIO.BAS` in the posix build, the web form with the HTTP
test) and on the board (the author: "it works").
