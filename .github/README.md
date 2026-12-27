# RunCPM on the ESP32-C3 SuperMini

A port of [RunCPM](https://github.com/MockbaTheBorg/RunCPM) 6.9, the Z80 CP/M 2.2
emulator by Marcelo Dantas, to the **ESP32-C3 SuperMini** board, with:

- the **CP/M console over telnet** (WiFi). The USB serial port carries only the
  debug log;
- an optional **display** that shows a window of the 80×24 CP/M screen, moved
  with an analog joystick: Nokia 5110, 128×64 ST7565/ST7567, 128×64 I2C OLED,
  240×240 ST7789, 128×128 ST7735S or ILI9163C (colours on the colour displays);
- an **HTTP file server** to download, upload, delete and rename the files of
  the CP/M drives from a browser, and to set the display;
- a **WiFi Hayes modem** on Z80 I/O ports, and **WTERM**, a CP/M communication
  program for it (terminal, phonebook, XMODEM/YMODEM, capture, scripts), to
  call telnet BBSes from CP/M;
- a **speaker**: the console's BEL, notes queued by CP/M programs, and an
  emulated **YM2149** sound chip on the MSX ports, with `PSGPLAY` for `.PSG`
  music files;
- two **user GPIOs** for CP/M programs: an output (GPIO8, also the disk LED)
  and an input/output/analog input (GPIO3);
- disks on a **microSD card** (FAT16/FAT32) with CRC on every transfer, and the
  settings in a text file on the card (`config.ini`).

Port by Paolo Iocco, 2026. Version 1.0 (tag `v1.0`).

![CP/M running on the board](../esp32c3/hardware/photos/running.jpg)

The full manual is [`esp32c3/README.md`](../esp32c3/README.md);
[`esp32c3/OPEN_POINTS.md`](../esp32c3/OPEN_POINTS.md) is the history of the
tests on the board, [`esp32c3/AUDIT.md`](../esp32c3/AUDIT.md) the phase 8
review. The original RunCPM documentation is [`readme.md`](../readme.md).

## Hardware

**The board on EasyEDA / OSHWLab:
<https://oshwlab.com/paolo.iocco/project_hsazzzwu>** (schematic and PCB).
It is the same PCB as the PocketTape project; pins, bill of materials and
photos: [`esp32c3/hardware/`](../esp32c3/hardware/README.md).

| GPIO | Use |
|---|---|
| 4 | SPI SCK (SD and display) |
| 5 | SPI MISO (SD) |
| 6 | SPI MOSI (SD and display) |
| 7 | SD chip select |
| 8 | blue LED (active low): disk activity; also an output for CP/M programs |
| 20 | display chip select (ST7789: its own SPI clock; OLED: SDA) |
| 21 | display D/C (OLED: SCL) |
| 9 | display reset, shared with the BOOT button: driven low only, open drain |
| 0, 1 | joystick axes (ADC1) |
| 2 | joystick button (strapping pin: do not hold it at power-on) |
| 10 | speaker (PWM): a passive piezo, or an 8 Ω speaker through an NPN transistor |
| 3 | input, output or analog input for CP/M programs |

- The joystick is powered from **3V3**, not 5 V. The ESP32-C3's inputs are not
  5 V tolerant.
- GPIO20/21 are the pins of UART0, so the board must be built with
  **USB CDC On Boot: Enabled** (a compile error says so otherwise).
- The display type goes in `RunCPM/hardware/esp32/my_display.h`, a file of
  your own that updates never overwrite (template: `my_display.h.example`).
  Without it there is no display: the console is telnet only, and the display
  and joystick pins are left as at reset.
- The ST7789 240×240 without a CS pin (e.g. GMT130) has its SCL on GPIO20: the
  firmware moves the SPI clock there only during display transfers, so the
  display never sees the SD traffic.

## Status

| Part | Tested on the board | Tested on a PC only |
|---|---|---|
| CP/M, SD card, telnet console, command history, `QUIT`, `EXIT` | yes | |
| SD CRC and card error log | yes | |
| Nokia 5110, ST7789 240×240, ILI9163C 128×128, I2C OLED; joystick | yes | |
| 128×64 ST7565/ST7567, ST7735S 128×128 | | yes (builds, image previews) |
| HTTP file server (download, upload, delete, rename), web settings | yes | |
| `config.ini`, display settings and disk LED from the web page | yes | |
| WiFi modem and WTERM with real BBSes (ANSI, CP437 frames, colours) | yes | |
| WTERM file transfers (XMODEM, YMODEM), scripts | | yes (against lrzsz) |
| Speaker: BEL, notes, volume, YM2149, 8 Ω speaker with a BC337 | yes | |
| User GPIOs (GPIO8, GPIO3) | yes | |

Known board limits:
- The SuperMini's radio often needs one or two attempts to join the access
  point at boot. The firmware retries by itself and connects within a few
  seconds (see `esp32c3/AUDIT.md`).
- At full power many SuperMini boards cannot authenticate: the firmware
  connects at 8.5 dBm and goes to 19.5 dBm once connected.

## Software versions

| Component | Version |
|---|---|
| RunCPM upstream | commit `12fc57a` (RunCPM 6.9) |
| Arduino core `esp32:esp32` | 4.0.0 or 3.3.12 (both tested) |
| SdFat | Bill Greiman's 2.3.0, or "SdFat - Adafruit Fork" 2.3.103 (both tested) |
| U8g2 (olikraus) | 2.36.19 |
| arduino-cli | 1.6.0 (or the Arduino IDE 1.8) |

## Build

With arduino-cli:

```sh
arduino-cli config add board_manager.additional_urls \
    https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32@4.0.0
arduino-cli lib install SdFat@2.3.0
arduino-cli lib install U8g2@2.36.19

tools/build_esp32c3.sh                      # build
tools/build_esp32c3.sh -u -p /dev/ttyACM0   # build and upload
```

The script uses the FQBN
`esp32:esp32:nologo_esp32c3_super_mini:CDCOnBoot=cdc,PartitionScheme=huge_app`
and `-DSDFAT_FILE_TYPE=1`.

With the Arduino IDE:

1. Install the ESP32 core (same board manager URL), **SdFat** (either of the
   two above) and **U8g2**.
2. Open `RunCPM/RunCPM.ino` (the folder must be called `RunCPM`). Choose the
   board **Nologo ESP32C3 Super Mini**, **USB CDC On Boot: Enabled** and
   **Partition Scheme: Huge APP (3MB No OTA/1MB SPIFFS)**: the firmware is
   1.2–1.3 MB, too large for the default scheme.
3. Build and upload. If the upload does not start: hold BOOT, press and
   release RESET, release BOOT.

`RunCPM/build_opt.h` turns on SdFat's CRC (`-DUSE_SD_CRC=2`): keep it next to
`RunCPM.ino`. The boot log says `CRC on`.

## microSD card

FAT32 (or FAT16), not exFAT. To prepare it:

```sh
tools/prepare_sd.sh /media/$USER/SDCARD
```

This creates `A/0/` with the RunCPM master disk, and adds the programs of this
port (`WTERM`, `ZMC`, the modified `TE`, `BENCH`, `BEEP`, `PSGPLAY`, the BASIC
examples) and the example files `config-example.ini` and `modem-example.ini`.

```
/config.ini     network, display and LED settings
/modem.ini      modem settings and phonebook (written by the modem)
/AUTOEXEC.TXT   optional: a CP/M command run at every CCP start
/A/0/           drive A:, user area 0
/B/0/ ... /P/0/ more drives, when the folders exist
```

CP/M needs upper-case 8.3 file names. Long file names are not usable.

## Configuration

`config.ini` in the root of the card is read at every boot, before the WiFi
starts:

```ini
; comments on lines of their own: a value runs to the end of its line
ssid     = network-name
password = network-password
; telnet runcpm.local, http://runcpm.local/
hostname = runcpm
; dhcp, or a fixed address with gateway (and optional subnet, dns)
ip       = dhcp
; display settings, per display type (also from the web page)
st7789.rotation = 90
nokia.contrast  = 60
; off: the LED is driven only by CP/M programs
disk_led = on
```

- A wrong line is reported on the serial log with its number, and skipped.
- `RunCPM/wifi_secrets.h` (two `#define`s, `WIFI_SSID` and `WIFI_PASSWORD`,
  never committed) is an optional fallback WiFi.
- Other options are in `RunCPM/network_config.h` (ports, TX power, roaming,
  HTTP on/off or read-only), in `my_display.h` (display type, font, rotation,
  colours) and in the board file (pins, joystick axes, modem, speaker, GPIOs).

## Use

**Telnet.**
- `telnet runcpm.local` gives the CP/M console: one client at a time.
  CP/M keeps running when the client leaves, and the next client gets the
  screen redrawn.
- At the `A0>` prompt the up and down arrows recall the last five commands.
  `QUIT` closes the telnet session and leaves CP/M running.
- `EXIT` ends CP/M and writes every open file to the card: then it is safe to
  switch off. A key press reboots.
- Bytes 80h–FFh (the IBM PC character set of the BBSes) are sent to the
  client as UTF-8, so frames and accents look right in any terminal.

**Browser.**
- `http://runcpm.local/` lists the drives and files, and lets you download,
  upload (8.3 names, up to 8 MB), delete and rename them.
- It also sets the display (contrast, rotation, colours) and unhooks the LED
  from the disk activity.
- It works only while no telnet client is connected, and CP/M pauses during a
  transfer.
- Requests sent by pages of other sites are refused.
- There is no password: it is meant for a trusted home network. Use a VPN to
  reach it from outside, not a port forward.

**Display and joystick.**
- The display shows a window of the CP/M screen. By default it follows the
  cursor until the lever is moved; the button switches between following
  and the window you chose.
- ANSI sequences, including scrolling regions and the VT100 line-drawing set,
  are understood.
- ANSI colours become negative cells on the monochrome displays, and real
  colours on the colour ones.

**Modem and WTERM.**
- The modem is on Z80 ports 10h–13h (6850-like status, data, lines, 1/100 s
  timer).
- Hayes commands include `ATDhost[:port]`, `ATDSn`, `AT&Zn=host[:port][,name]`,
  `+++`, `ATH`, `AT&W` and `ATNETn` (telnet or raw TCP).
- Run `A>WTERM`, then `ATDvert.synchro.net` for example. `^\` opens WTERM's
  menu: `R`/`S` receive or send files, `C` capture, `Q` quit.

**Speaker.**
- Ports 14h–19h: frequency, duration, volume and voice of queued notes (four
  voices: the beeper and the three YM2149 channels), from any language.
- Ports A0h–A2h: the YM2149 registers, as on an MSX.
- On the card: `BEEP`, `PSGPLAY` (`.PSG` files), `MELODY.BAS`, `PLAY.BAS` and
  `PLAY3.BAS` (MSX-style music strings), `PSGDEMO.BAS`.
- On the PC: `tools/midi2play.py` turns a MIDI file into PLAY/PLAY3 strings;
  `tools/psgplay/` plays `.PSG` files on Linux with the same YM2149 code.

**User GPIOs.**
- Ports 1Ah–1Dh: GPIO8 level; GPIO3 mode (input, pull-up, pull-down,
  output, analog), level and analog reading. Example on the card: `GPIO.BAS`.

**Serial log.**
- USB CDC, any speed: boot, WiFi, telnet, HTTP, modem and SD card events.
- Commands typed there: `wifi`, `tx <dBm>`, `joy`.

## Tests

`tests/run_tests.sh` runs the host tests (g++, Python 3):
- the telnet protocol filter and CP437/UTF-8;
- HTTP paths and operations, on a simulated SD card and web server;
- the `config.ini` parser;
- the virtual terminal and the joystick;
- the modem;
- the sound engine (YM2149, queues, DC guard) and the user GPIOs;
- `midi2play.py` and the Linux `psgplay`;
- a CP/M session on the Linux build of RunCPM (modem, sound and GPIO ports
  included);
- WTERM against a test BBS with lrzsz.

The phase 8 audit also ran them with AddressSanitizer/UBSan and fuzzed every
parser that reads data from the network or the card (`esp32c3/AUDIT.md`).

## Repository layout

| Path | Contents |
|---|---|
| `RunCPM/` | firmware: RunCPM plus `console_telnet.h`, `http_files.h`, `display_*.h`, `vterm_core.h`, `modem_*.h`, `sound_*.h`, `userio_*.h`, `net_config.h`, `cp437.h`, `build_opt.h`, board file `hardware/esp32/esp32_c3_supermini.h` |
| `esp32c3/` | manual, test procedures, history of the tests, audit |
| `esp32c3/hardware/` | EasyEDA link, pins, bill of materials, photos |
| `esp32c3/wterm/` | WTERM source (C, z88dk) |
| `esp32c3/te/` | complete source of the modified TE editor |
| `esp32c3/zmc/` | notes on ZMC (file manager) |
| `tools/` | build script, SD preparation, files for the card, `midi2play.py`, `psgplay/` |
| `tests/` | host tests |

## Licences and credits

- **RunCPM**: MIT licence, © Mockba the Borg (Marcelo Dantas) and
  contributors. The port's changes and additions are under the same licence.
- **WTERM**: MIT licence, © 2026 Paolo Iocco (`esp32c3/wterm/LICENSE.txt`).
- **TE** text editor by Miguel García (FloppySoftware): GNU GPL v2 or later.
  The modified version adds bold keys and a Backspace that deletes to the
  left; its complete source is in `esp32c3/te/`.
- **ZMC** file manager by Volney Torres, Martin Homuth-Rosemann and Steven
  Hirsch: MIT licence; built unchanged from
  <https://github.com/lu1pvt/zmc-cpm>.
- **BENCH**, **BEEP**, **PSGPLAY**, the BASIC examples (`tools/sd/A0/`),
  `midi2play.py` and `psgplay`: written for this project, MIT licence like
  the rest of the port.
- **SdFat** by Bill Greiman (MIT) and **U8g2** by olikraus (BSD-2), used as
  Arduino libraries.
- The CP/M master disk comes from the RunCPM repository.
