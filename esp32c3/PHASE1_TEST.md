# Phase 1 – RunCPM core, SD card and telnet

Goal: CP/M boots from the microSD card and is used over telnet. Display and
joystick are **not** involved. Move on to phase 2 only after confirmation.

## 1. `#define`s to check or set

### `wifi_secrets.h` (yours, created once)

Two lines, `#define WIFI_SSID "…"` and `#define WIFI_PASSWORD "…"` (a 2.4 GHz
network: the C3 does not see 5 GHz), in the sketch folder next to
`network_config.h` or in `~/Arduino/libraries/wifi_secrets/` (README §4).
The project does not contain it and never overwrites it.

### `RunCPM/network_config.h` (ready, not to be edited)

It is replaced whole at every update. Current values:

| `#define` | Value |
|---|---|
| `NET_HOSTNAME` | `"runcpm"` → `runcpm.local` |
| `TELNET_PORT` | 23 |
| `NET_STATIC_IP`, `NET_GATEWAY`, `NET_SUBNET`, `NET_DNS` | not defined → DHCP; for a fixed address a DHCP reservation on the router is better (MAC in the log) |
| `WIFI_TXPOWER` | `WIFI_POWER_8_5dBm` to connect: at full power this board does not connect (`reason 2`) |
| `WIFI_TXPOWER_CONNECTED` | `WIFI_POWER_19_5dBm` once connected: at 8.5 dBm telnet stalls for seconds |
| `WIFI_BSSID`, `WIFI_NO_ROAMING` | not defined → strongest AP chosen, and roaming (README §4) |
| `CONSOLE_MIRROR_SERIAL` | not defined (it would copy the CP/M output to the serial port too) |
| `DISABLE_HTTP` | not defined → HTTP download on (not part of this phase, but harmless) |

### `RunCPM/hardware/esp32/esp32_c3_supermini.h` (already set in the phase 1 zip)

| `#define` | Value for phase 1 |
|---|---|
| `DISPLAY_CONSOLE` | **commented out**: display and joystick unused, the firmware only keeps SCE high |
| `SDMHZ` | 20; if the SD card gives errors: 10, then 4 |

With `DISPLAY_CONSOLE` commented out **the U8g2 library is not needed**
(checked: it builds with SdFat only). Flash 1 184 293 bytes (90%).

### Arduino IDE

Board **Nologo ESP32C3 Super Mini**, **USB CDC On Boot: Enabled**, default
partition scheme, esp32 core 4.0.0, SdFat 2.3.0 (Bill Greiman).

## 2. What must appear on the serial port

Serial monitor (any baud rate). It can be opened after the boot too: the first
4 KB of log stay in the USB buffer. Every line starts with `[RunCPM]`:

```
[RunCPM] RunCPM 6.9 on ESP32-C3 SuperMini, telnet console
[RunCPM] WiFi: connecting to "YourNetwork" as runcpm
[RunCPM] WiFi: AP 12:34:56:78:9A:BC channel 6 RSSI -52 dBm WPA2/WPA3 11n 11ax, 4 other networks on this channel
[RunCPM] WiFi: scan: 11 networks, 1 with SSID "YourNetwork"
[RunCPM] WiFi: joining AP 12:34:56:78:9A:BC channel 6 RSSI -52 dBm
[RunCPM] http: read-only file server on port 80 (only while no telnet client)
[RunCPM] SD: OK, FAT32, 15193 MB, SPI 20 MHz
[RunCPM] CP/M: CCP started
[RunCPM] WiFi: connected to "YourNetwork", IP 192.168.1.50 (telnet runcpm.local port 23)
[RunCPM] heap: free 1xxxxx, min free …, largest block …
[RunCPM] mDNS: runcpm.local
```

- **IP**: the `WiFi: connected …` line (it comes after a few seconds, in the
  background: it can be before or after the SD lines).
- **SD**: `SD: OK, FAT32, <MB>, SPI 20 MHz` (or `FAT16` with small cards: fine
  too, checked with a 2 GB one). If `SD: init failed (error 0x.., data 0x..)`
  appears instead: card not FAT32, not inserted, contacts, or `SDMHZ` too
  high. Useful SdFat codes: `0x01` = no card answers (expected without an SD
  card); `0x0C` = the card answered the initialisation but reading sectors
  failed.
- **CP/M**: `CP/M: CCP started`. It repeats at every warm boot (end of a
  program, Ctrl-C at the prompt): that is normal.
- **WiFi that does not connect**: `WiFi: disconnected (reason N)`. 201 =
  network not found (wrong SSID, 5 GHz network, out of range); 15, 202 or 204 =
  wrong password (a **single** 202 at boot followed by `connected` is a failed
  first attempt, harmless: seen in phase 1); **2** (authentication expired) =
  the network is there but the exchange with the router does not complete: on
  the SuperMini it is almost always the TX power with the module's antenna, so
  enable `#define WIFI_TXPOWER WIFI_POWER_8_5dBm` in `network_config.h`; if
  that is not enough, router in WPA2 (not WPA3 only) and the board closer.
  Disconnects with the same reason are summarised (`x10`). The `WiFi: AP …`
  lines at boot tell how many access points have your SSID, on which channel,
  with which signal and which security (WPA2, WPA3, …).
- **Several access points with the same SSID** (mesh, repeaters; seen in phase
  1: two APs, channel 6 at −71 dBm and channel 1 at −86 dBm): before every
  attempt the firmware scans and joins the strongest one (`WiFi: joining AP
  …`); if it fails, it skips it for a minute and tries the next one. Once
  connected, if the average signal drops below −70 dBm it searches in the
  background and moves to an AP at least 8 dB stronger (`WiFi: roaming to AP
  …`; telnet stops for 1–2 s but stays open). Test: connect with telnet and
  move the board towards the other AP.
- Telnet connections: `telnet: client <IP> connected, RSSI <dBm>, AP <bssid>
  channel <n>` and `telnet: client <IP> dropped (<reason>), RSSI <dBm>`,
  followed by the summary `telnet: session <s> s, sent <bytes>, received
  <bytes>, network pauses over 200 ms: <n>, longest <ms>, weakest RSSI <dBm>`.
- WiFi quality: `WiFi: AP <bssid>, RSSI <dBm>, channel <n>, TX power <dBm>` on
  connection. Roughly: above −67 dBm good, between −67 and −75 fair, below −80
  telnet slow or jerky. `telnet: output blocked N ms by the network` = packets
  that do not reach the PC (TCP retransmissions): with many of these lines the
  problem is the radio link, not CP/M.
- Heap: note the `free` value at boot and after an hour of use
  (fragmentation).

### TX power test (slow link with a good RSSI)

If many `telnet: output blocked … ms` lines and `MISSING_ACKS` / `NOT_AUTHED`
disconnects appear even with RSSI −60 dBm, the problem is the board → access
point direction: the RSSI measures how well the board *hears* the access
point, not how well the access point hears the board (8.5 dBm).

1. Serial monitor open, line ending "Newline". From the PC: `ping
   192.168.1.161` in a separate terminal.
2. Connect with telnet, run `BENCH`, note the console result (bytes/s), the
   ping losses and times.
3. In the serial monitor type `tx 11`, then repeat `BENCH` and watch the ping.
   Then `tx 13`, `tx 15`, `tx 17`, `tx 19.5`.
4. Report for each value: BENCH console result, ping losses/times, `output
   blocked` lines and disconnects. The firmware now connects at 8.5 dBm and
   switches by itself to 19.5 dBm (`WIFI_TXPOWER_CONNECTED`); with `tx` other
   values can be tried without rebuilding.

## 3. Display not connected or idle

- With `DISPLAY_CONSOLE` commented out the firmware only touches GPIO20 (SCE
  high, display deselected). Display connected or not makes no difference; if
  connected it stays blank or shows random content: normal in this phase.
- The SPI bus is used by the SD card only: no conflict with the display is
  possible.
- GPIO0/1/2 (joystick) are not configured. If the joystick is fitted, **do not
  hold the lever pressed at power-on** (GPIO2 is a C3 boot pin).
- GPIO9 (display RST/BOOT) is not touched.
- Blue LED: it blinks at every disk access.

## 4. Step zero: without the SD card (2 minutes)

Checks the ESP32, WiFi, telnet and error handling before the SD card comes
into play. No firmware change.

1. Board **without a microSD card**, power on with the serial monitor open.
   Expected:
   ```
   [RunCPM] RunCPM 6.9 on ESP32-C3 SuperMini, telnet console
   [RunCPM] WiFi: connecting to "YourNetwork" as runcpm
   [RunCPM] http: read-only file server on port 80 (only while no telnet client)
   [RunCPM] SD: init failed (error 0x.., data 0x..)
   [RunCPM] CP/M halted
   [RunCPM] WiFi: connected to "YourNetwork", IP 192.168.1.50 (telnet runcpm.local port 23)
   [RunCPM] heap: …
   [RunCPM] mDNS: runcpm.local
   ```
   (the WiFi lines can come in a different order). Blue LED: a continuous
   double blink = CP/M halted.
2. `telnet runcpm.local` (or the IP). The client sees the screen redrawn at
   once: the RunCPM start message, `Unable to initialize SD card.`, `CPU
   halted.` and `RunCPM halted. Press any key to reboot.` (with the previous
   firmware only the last line arrived).
3. Press a key in telnet: serial `Rebooting on user request`, the board
   restarts (telnet closes) and point 1 repeats.
4. Expected result: IP, mDNS, telnet and reboot work. If something fails here,
   it is WiFi/network or configuration, not the SD card.

## 5. Preparing the microSD card

- **FAT32** (or FAT16). **exFAT is not supported** (`SDFAT_FILE_TYPE 1`): cards
  larger than 32 GB come formatted exFAT and give `SD: init failed`. Format
  them FAT32 or use a card of 32 GB or less.
- Linux/macOS: `sh tools/prepare_sd.sh /path/to/the/sd`. By hand: folders
  `A/0/` in the root with the contents of `DISK/A0.zip` inside; optionally
  `tools/sd/AUTOEXEC.TXT` in the root.
- 8.3 file names. Other drives: folders `B/0/`, `C/0/` …; user areas: `A/1/` …
- The SD card already worked in the previous project; here it runs at 20 MHz
  on the shared bus. If there are read errors or `init failed` with a good
  FAT32 card, lower `SDMHZ` to 10 (then 4).

## 6. Checklist with the SD card

### Connection
1. Insert the prepared SD card, power on, read on the serial port `SD: OK,
   FAT32, …`, `CP/M: CCP started` and the IP.
2. `telnet runcpm.local` (Windows: PuTTY, type *Telnet*; if `.local` does not
   resolve, use the IP). The screen is redrawn as it was; if it is empty press
   **Enter** → `A0>`.
3. `DIR`, `DIR *.COM`, `STAT` (free space), `B:` (if you created `B/0` on the
   SD card).
3b. **`BENCH`** (if missing: copy `tools/sd/A0/BENCH.COM` to `A/0/` on the SD
   card). After about 10 s it shows the CPU (equivalent Z80 MHz), disk write
   and read (KB/s), the check of the data read back (`Disk data: read back
   correctly`) and the telnet console speed (bytes/s), each compared with a
   typical CP/M machine: Z80 at 4 MHz, floppy (about 5/10 KB/s), terminal at
   9600 baud. Note the numbers and the RSSI of the `telnet: client …
   connected` line.

### Writing and building
4. **MBASIC**: `MBASIC`, then `10 FOR I=1 TO 10:PRINT I,I*I:NEXT`, `RUN`,
   `SAVE "PROVA"`, `SYSTEM`; `DIR PROVA.BAS`; `MBASIC PROVA` to load it again.
5. **Z80 assembler**: `Z80ASM CONSOLE7/F` → creates `CONSOLE7.COM`; run it.
6. **8080 assembler + LOAD**: `ASM DUMP` → `DUMP.HEX`, `LOAD DUMP` →
   `DUMP.COM`, `DUMP DUMP.COM`.
7. **Full-screen editor**: `TE PROVA.TXT` (TE is configured for an ANSI
   terminal, fine with telnet/PuTTY). Write, save, quit, `TYPE PROVA.TXT`. Line
   editor: `ED`.

### Text games
8. There are no games on disk A0. Copy to the SD card (from the PC) the game's
   `.COM` and data files into `A/0/` or another drive (`B/0/`), with **8.3
   names**. Then run them from telnet. Adventures and interactive games are a
   good test of character-by-character input and continuous output.

### Disconnect and reconnect (the state must not be lost)
9. In MBASIC with a program loaded: close the telnet window, open it again,
   press Enter → still in MBASIC (`LIST` shows the program).
10. During a long output (`10 PRINT I:I=I+1:GOTO 10`, `RUN`): close telnet;
    open it again after a while → the program is still running; Ctrl-C stops
    it. While you are out the output is sent to nobody (only the 80×24 screen
    to redraw remains), so the program runs faster; once back, it returns to
    the speed of the link. What you type while a program runs reaches it only
    if it reads it (MBASIC during `RUN` only checks Ctrl-C and Ctrl-S): it is
    not a sign of slowness.
10b. **Slow second session?** Leave, come back and run `BENCH` again at the
    prompt: compare with point 3b. Send the serial lines `telnet: client …
    connected` and `telnet: session …` of both sessions (AP, RSSI, network
    stalls) and, if there was one, the MBASIC program running.
11. Two clients: with a session open, connect from a second PC/phone → the
    first one gets `*** Session taken over by another client ***` and is
    closed.
12. "Dead" client: switch off the PC's WiFi with telnet open → reconnect from
    another device: it gets in at once (the new client replaces a dead one
    too).
13. Repeat 10–20 quick connects/disconnects: no hang, CP/M always answers, the
    heap on the serial port does not keep going down.
14. Switch the access point off for ~30 s and on again: on the serial port
    `WiFi: disconnected`, then `WiFi: connected` again; reconnect with telnet
    and the CP/M session is intact.
15. `EXIT` → `RunCPM halted. Press any key to reboot.`; a key restarts the
    board.

### Access from outside
16. Telnet has no password (by choice). **Do not open port 23 on the router**:
    anyone on the Internet would get the CP/M session and (through HTTP) the
    SD card. Use a VPN to home (WireGuard on the router, Tailscale, …) and
    connect to the board's home IP as on the LAN. `runcpm.local` (mDNS)
    usually does not cross the VPN: use the IP (static or reserved).

## 7. What to report

- The serial log from boot (even partial) and the IP, both for step zero and
  with the SD card.
- The `BENCH` results (points 3b and 10b).
- Result of step zero and of points 1–16, with any hangs, strange characters,
  keys that do not work (Backspace, arrows, Ctrl-C), slowness.
- Client used (Linux/macOS telnet, PuTTY, phone app).
