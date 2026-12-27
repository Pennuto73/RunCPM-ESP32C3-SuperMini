# Phase 7 – WiFi modem and WTERM

Goal: an emulated Hayes modem that CP/M programs use like a serial port with a
modem, and a communication program on a par with QTERM (WTERM). Details in
README §14 (modem) and in `esp32c3/wterm/README.md` (WTERM). Move on to the
next phase only after confirmation.

In short:
- the modem sits on Z80 ports 10h–13h and uses the console's WiFi;
- settings and phonebook in **`modem.ini`** in the root of the SD card (not in
  `config.ini`): the modem creates it the first time you save;
- **WTERM**: `A>WTERM`, menu key `^\` (Ctrl + `\`), then `?` for help.

## 1. What is in the zip

`RunCPM_fase7.zip` contains what changed since flashing
`RunCPM_fase6b_v3.zip`:

- `RunCPM/modem_core.h`, `RunCPM/modem_net.h`, `RunCPM/modem_port.h` (new):
  the modem.
- `RunCPM/modem_posix.cpp` (new): the modem for the Linux build of the tests.
  The IDE compiles it but it is empty (all inside `#ifndef ARDUINO`).
- `RunCPM/abstraction_arduino.h`, `RunCPM/abstraction_posix.h`: ports 10h–13h
  go to the modem.
- `RunCPM/hardware/esp32/esp32_c3_supermini.h`: `#define WIFI_MODEM`
  (commented out = no modem).
- `RunCPM/RunCPM.ino`: `telnet, LCD, HTTP, config.ini, WiFi modem` in the
  banner.
- `RunCPM/Makefile.posix`: `make posix MODEM=1 build`.
- `SD/A/0/WTERM.COM`: the program; `SD/modem-esempio.ini` (now
  `modem-example.ini`): a commented example of `modem.ini`.
- `esp32c3/wterm/`: WTERM's source, `build.sh`, notes, licence.
- `tools/sd/A0/WTERM.COM`, the `modem.ini` example, `tools/prepare_sd.sh`; PC
  tests in `tests/modem/`, `tests/posix/run_modem.py`, `tests/run_tests.sh`;
  `.gitignore`.
- Documentation: this file, `README.md` (§2, §6, §9, §10, §12, §14), the open
  points.

Copy the contents of `SD/` to the SD card (`A/0/WTERM.COM` and the example in
the root). Your `config.ini` and your `wifi_secrets.h` are not in the zip and
stay as they are.

Build and upload as for phase 6b (same board, **Huge APP**).

## 2. What is needed

- The serial log (Serial Monitor at 115200), as always.
- For tests 3–8, **a PC on the same network** acting as the "BBS". The
  instructions are for Linux, with three programs from the distribution's
  packages:
  ```
  sudo apt install netcat-openbsd socat lrzsz
  ```
  Below, `PC-IP` is the PC's address (`hostname -I`). If the PC has a
  firewall, port 2323 must be open.
- For test 9 (optional), a real telnet BBS of your choice.

## 3. The tests

The author's results on the board: tests 1, 2, 3, 4 ("tried by chance"), 9 and
10 fine. Tests 5, 6, 7 and 8 not done: the author will do test 5 later,
downloading from a real BBS instead of with `socat`; 6, 7 and 8 remain tested
on the PC only.

### Test 1 – Start and AT commands

1. Start the board and connect with telnet: the banner has `  telnet, LCD,
   HTTP, config.ini, WiFi modem`.
2. `A>WTERM`: `WTERM 1.0 - terminal for the RunCPM WiFi modem` and `Type AT
   commands, or ^\ D for the phonebook.` appear.
3. Type `AT` and Enter: `OK`.
4. `ATI1`: a line with the WiFi name, the board's IP and the signal (`RSSI …
   dBm`), then `OK`.
5. `AT&V`: the settings (`E1 V1 Q0 NET1 S7=30 S12=50 TTYPE=ANSI`), no `&Z` line
   (empty phonebook), `OK`.
6. `ATV0` then `AT`: it answers `0` instead of `OK`. `ATV1` to go back.
7. A command that does not exist, for example `ATK`: `ERROR`.

Tell me what you see in 1, 4 and 5. In the serial log: `modem: no modem.ini in
the SD root, factory settings` (at WTERM's first start or the first command).

### Test 2 – Phonebook and `modem.ini`

1. In WTERM: `^\` then `D`. `Phonebook (empty phonebook)` appears.
2. `A`, number `1`, host `PC-IP:2323`, name `Home PC`. The phonebook now shows
   entry 1. Enter to go back.
3. `AT&Z?`: `&Z1=PC-IP:2323,Home PC`, then `OK`.
4. `ATE0` and `AT&W`: `OK` (settings saved). `ATE1` and `AT&W` again.
5. Leave WTERM (`^\` `Q`), switch off, look at the SD card on the PC: the
   root has `modem.ini` with the settings and the line `1 = PC-IP:2323, Home
   PC`.
6. Put the SD card back, restart, `WTERM`, `AT&V`: entry 1 is still there.

In the log: `modem: phonebook 1 = …`, `modem: settings saved in modem.ini
(AT&W)`.

### Test 3 – Call, text, `+++`, hang up (raw TCP)

On the PC: `nc -l 2323` (it waits).

1. In WTERM: `ATNET0` (no telnet protocol: `nc` does not speak it), then `^\`
   `D` and `1`. `CONNECT` must appear.
2. Type something in WTERM: it appears in the `nc` window. Type something in
   `nc` and Enter: it appears in WTERM.
3. Wait a second, type `+++`, wait a second: `OK` (you are in command mode,
   the connection stays). `ATI1` shows `on line: …, N bytes sent, M
   received`. `ATO`: `CONNECT`, on line again.
4. `^\` `H`: `[hung up]`; `nc` on the PC ends.
5. `nc -l 2323` again, dial, then close `nc` with Ctrl-C: WTERM shows `NO
   CARRIER`.

In the log: `modem: connected to …:2323 (raw)`, `modem: call ended after N s,
… bytes sent, … received`, `modem: connection … closed by the remote side`.

### Test 4 – Call errors

1. `ATDname.that.does.not.exist`: `NO ANSWER` (unknown name).
2. `ATDPC-IP:2324` (closed port): `BUSY`.
3. `ATS7=5`, then `ATD10.255.255.1` (an address that does not answer): after 5
   seconds `NO ANSWER`. `ATS7=30` to go back.
4. During a slow call (like 3) press a key: `NO CARRIER` at once.

### Test 5 – Receiving files (YMODEM), speed

On the PC prepare two files and put them "on the air":
```
head -c 65536 /dev/urandom > prova1.bin
head -c 300000 /dev/urandom > prova2.bin
socat TCP-LISTEN:2323,reuseaddr EXEC:'sz --ymodem prova1.bin prova2.bin'
```
1. In WTERM (still `ATNET0`): dial entry 1, then at once `^\` `R` `Y`.
2. The bytes scroll by; at the end `[2 file(s) received]`. Note how long
   `PROVA2.BIN` (300 KB) takes: I need the real speed.
3. `^\` `H` to hang up (if the PC did not).
4. Check: download `PROVA1.BIN` and `PROVA2.BIN` from the HTTP page (with no
   telnet connected) and compare them on the PC with the originals:
   ```
   cmp prova1.bin PROVA1.BIN
   cmp prova2.bin PROVA2.BIN
   ```
   `prova1.bin` must be identical. For `prova2.bin` (300 000 bytes, not a
   multiple of 128) `cmp` must only say `EOF on prova2.bin`: the CP/M copy has
   the `^Z`s of the last record in addition.

### Test 6 – Sending files (XMODEM-1K and YMODEM)

1. On the PC: `socat TCP-LISTEN:2323,reuseaddr EXEC:'rz --xmodem -c ritorno.bin'`
2. In WTERM: dial entry 1, `^\` `S` `K`, file `PROVA1.BIN`. The bytes go up
   1024 at a time; at the end `[sent …]`.
3. On the PC: `cmp prova1.bin ritorno.bin` → identical.
4. On the PC: `mkdir arrivo && cd arrivo && socat TCP-LISTEN:2323,reuseaddr EXEC:'rz --ymodem'`
5. In WTERM: dial, `^\` `S` `Y`, file `PROVA*.BIN`: both go.
6. On the PC, in `arrivo/`: `prova1.bin` identical to the original;
   `prova2.bin` 300 032 bytes long (CP/M counts in 128-byte records).

### Test 7 – Aborting a transfer

1. On the PC: `head -c 2000000 /dev/urandom > grande.bin` and
   `socat TCP-LISTEN:2323,reuseaddr EXEC:'sz --xmodem -k grande.bin'`
2. In WTERM: dial, `^\` `R` `K`, file `GRANDE.BIN`.
3. After a few seconds press `^C` (or ESC): `[cancelled]` within a moment;
   WTERM stays there (no CP/M prompt), `socat` on the PC ends.
4. `^\` `F`, `ERA GRANDE.BIN`, Enter to go back.

### Test 8 – Scripts

1. Create `PROVA.SCR` with TE (`A>TE PROVA.SCR`) or upload it from the HTTP
   page:
   ```
   DIAL 1 nolink
   SEND "hello from the script\r"
   WAIT "ok" 30 timeout
   ECHO "saw ok"
   HANGUP
   EXIT
   :timeout
   ECHO "no ok in 30 seconds"
   HANGUP
   EXIT
   :nolink
   ECHO "the PC does not answer"
   ```
2. On the PC: `nc -l 2323`.
3. `A>WTERM PROVA.SCR` (with `ATNET0` saved: if not, first `WTERM`, `ATNET0`,
   `AT&W`, then quit). `hello from the script` appears in `nc`; type `ok` and
   Enter: WTERM shows `saw ok`, then hangs up.
4. Do it again without `nc` on the PC: `the PC does not answer`.

### Test 9 (optional) – A real telnet BBS

1. `ATNET1` (telnet protocol, the default; `AT&W` if you had saved it at 0).
2. `ATDname.of.the.bbs:port`: `CONNECT`, then the BBS's welcome.
3. Go through the menus; if the BBS has a file area, download a file with
   XMODEM or YMODEM.
4. Leave with the BBS's command (the BBS hangs up: `NO CARRIER`) or `^\` `H`.

Tell me the BBS and how it went: colours and menus depend on your telnet
client, not on WTERM. The frames must come out as lines both in the terminal
(plain telnet, no settings) and on the display.

The author's first test (Vertrauen, `vert.synchro.net`): colours and menus fine,
but the frames came out as letters (`ZDD?`, `3`, `@DDY`), in the terminal and
on the display. Causes and fixes:
- RunCPM cleared bit 7 of the console: WTERM now asks for it (BDOS 230);
- bytes 80h–FFh (the BBSes' code page 437) reached the terminal as they were,
  and a UTF-8 terminal does not show them: the telnet console now sends them
  as UTF-8 (`TELNET_UTF8`, `RunCPM/cp437.h`);
- the display cleared bit 7 and its fonts have no frames: now it draws them
  (`display_render.h`).

The author's second test: frames right in telnet and "fairly good" on the
display, but complex ANSI pictures got garbled on the display (sequences the
display did not know) and coloured backgrounds disappeared. Fixes:
- the display's terminal now knows the BBS sequences that were missing
  (`ESC[s/u`, `ESC[n E/F/X/S/T/b`, …; README §13);
- colours: on the Nokia and the 128×64 the cells with a background (reverse
  video too) are in negative, on the ST7789 they have their colours;
- the VT100 graphics set (`ESC ( 0`): ZMC's frames are now lines on the
  display too.

To try again on the display: a BBS with ANSI pictures (Vertrauen is fine), the
menu bars in negative (or in colour on the ST7789), and `ZMC` with line frames
and the selection bar in negative.

The author's result on the board: "zmc works". On Vertrauen the display still
showed "screens full of escape codes", "not always, but in the screens with
animations", while telnet was all right. Without the real bytes it was not
known which sequence it was; the ones still missing were added: the scrolling
region (`ESC[t;b r`, used by animations), the strings `ESC P/]/_/^/X … ESC \`
(SyncTERM), sequences with intermediates, `ESC =` followed by `ESC`. To try
again; if it remains, a WTERM capture (`^\` `C`) of the screen shows the exact
bytes.

The author's result on the board after these fixes: "the animations now look
right".

### Test 10 – Quitting with the line up

1. Dial (with `nc -l 2323` on the PC), then `^\` `Q`: `The line is up. Hang
   up?`
2. `N`: back at the CP/M prompt, `nc` stays connected.
3. `A>WTERM`: `[on line]`; type something, it reaches `nc`.
4. `^\` `Q` and `Y`: hangs up and quits.

## 4. What to send me

For each test: "fine" or what happened, and the serial log of the tests that
fail. From test 5, the time of the 300 KB file.
