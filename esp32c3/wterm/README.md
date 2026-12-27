# WTERM – terminal and file transfer for the WiFi modem

`WTERM.COM` on the SD card (`A:`) is a communication program for CP/M 2.2,
written for this project in the style of QTERM. It talks to the firmware's
**WiFi modem** (Z80 ports 10h–13h, README §14): it calls BBSes and computers
over telnet or TCP, and downloads and sends files.

What it does:
- terminal: what arrives from the line goes to the screen, the keys go to the
  line. ANSI sequences pass through unchanged, so your telnet client (or the
  LCD) interprets them;
- dialling and a **phonebook** (20 entries, saved in `modem.ini` by the
  modem);
- **XMODEM** (checksum and CRC), **XMODEM-1K**, **YMODEM** batch, receive and
  send, with several files and wildcards when sending;
- **capture** to a file of what arrives;
- sending a text file, with or without line feeds and with a pause per line;
- **scripts** (`.SCR`): dial, wait for a text, send, transfers;
- disk commands: DIR, ERA, REN, change drive and user;
- local echo, line feed after CR, hang up, line status.

What it does not do: Kermit, ZMODEM, its own terminal emulation (not needed:
the terminal is your telnet client).

## BBS colours and frames

Your telnet client draws the colours and cursor moves (ANSI). The frames and
accented letters of BBSes are 8-bit bytes of the IBM PC code page 437: WTERM
passes them as they are (RunCPM normally clears bit 7 of console output; WTERM
turns that off with BDOS 230 and restores the default on exit). The firmware
converts them: the telnet client gets them as UTF-8, so frames look right in
any current terminal (Linux, macOS, Windows Terminal, PuTTY) with no settings;
the LCD draws them as lines, with blocks, shades and accented letters (README
§13 and §14). Accented letters typed on the keyboard reach the BBS as CP437
characters.

## Starting it

```
A>WTERM               terminal; the keys go to the modem (AT commands)
A>WTERM 1             dial phonebook entry 1
A>WTERM bbs.example.com:23
A>WTERM LOGIN.SCR     run the script
```

Without the modem in the firmware (`WIFI_MODEM`) WTERM says so and returns to
the prompt.

While not connected, what you type goes to the modem: `ATI1` shows the WiFi
status, `ATDbbs.example.com` dials, `AT&V` shows settings and phonebook (all
the commands are in README §14).

## The menu key: `^\` (Ctrl + `\`)

Press `^\`, then a letter:

| Key | What it does |
|---|---|
| `?` | help |
| `D` | phonebook and dialling (below) |
| `H` | hang up |
| `R` | receive files: `X` XMODEM, `K` XMODEM-1K, `Y` YMODEM batch |
| `S` | send files: `X`, `K`, `Y`; with YMODEM wildcards are allowed (`*.COM`) |
| `C` | capture to file on/off (if the file exists: `A` appends, `O` overwrites) |
| `T` | send a text file: asks whether to send line feeds too (`N` = CR only, for BBS editors) and a pause after each line in hundredths of a second |
| `E` | local echo on/off (for systems that do not echo characters) |
| `L` | line feed after each CR sent, on/off |
| `X` | run a script |
| `F` | disk: `DIR [file]`, `ERA file`, `REN new=old`, `B:`, `USER n`; Enter goes back |
| `I` | status: line, echo, capture, WiFi |
| `Z` | clear the screen |
| `Q` | quit (if the line is up, asks whether to hang up; `N` leaves the connection open) |
| `^\` | send `^\` to the line |

The Linux telnet client passes `^\` as it is. If your client uses it itself,
look in its settings for how to send it.

**ESC** (or `^C`, `^X`) aborts a transfer: WTERM sends the cancel request to
the other side and stays connected. After the abort it discards what arrives
until the line has been quiet for a second, so the BBS prompt may not show:
press Enter.

## Phonebook (`^\` `D`)

```
Phonebook
  1  Test BBS  (bbs.example.com:23)
Number or host[:port] to dial; A add/change, X delete, Enter = back
>
```

- a number dials that entry; a name (`host` or `host:port`) dials that;
- `A` adds or changes an entry: number, host[:port], name;
- `X` deletes an entry;
- Enter on its own redials the last number (or goes back).

The modem writes the entries to `modem.ini`, in the root of the SD card
(commented example: `modem-example.ini`).

## Transfers

Downloading from a BBS: start the send on the BBS (usually by choosing the
protocol from its menu), then `^\` `R` and the same protocol. With XMODEM
WTERM asks for the file name; with YMODEM the names come from the other side
and are reduced to upper-case 8.3. If the file exists, WTERM asks whether to
overwrite it (YMODEM: it overwrites it).

Sending: start the receive on the BBS, then `^\` `S`.

Notes:
- XMODEM works in 128-byte records: a file received with XMODEM ends padded
  with `^Z` up to a full record. YMODEM sends the real length and WTERM keeps
  it, except for the last record, which CP/M pads with `^Z`;
- when sending with YMODEM the declared length is that of the CP/M records (a
  multiple of 128): CP/M does not know the exact length of files;
- XMODEM-1K uses 1024-byte blocks when the receiver asks for CRC, otherwise
  128-byte blocks.

## Scripts

Text files (up to 4 KB), one command per line; the `.SCR` type can be omitted.
ESC stops the script.

| Command | What it does |
|---|---|
| `; text` | comment |
| `:name` | label |
| `DIAL entry\|host[:port] [label]` | dial; if it does not connect, jump to the label, or end if there is none |
| `WAIT "text" [seconds [label]]` | wait for the text (default 30 s); if it does not arrive, jump to the label, or end if there is none |
| `SEND "text"` | send the text: `\r` = CR, `\n` = LF, `^C` = Ctrl-C, `\"` = quotes |
| `ECHO "text"` | write the text on the screen |
| `PAUSE n` | wait n seconds |
| `GOTO label` | jump |
| `CAPTURE file` / `CAPTURE OFF` | capture on/off |
| `DOWNLOAD X\|K file`, `DOWNLOAD Y` | receive (with YMODEM the names come from the other side) |
| `UPLOAD X\|K\|Y file` | send (YMODEM: wildcards allowed) |
| `HANGUP` | hang up |
| `EXIT` | end of the script |

Example:

```
; LOGIN.SCR
DIAL 1 nolink
WAIT "name:" 20
SEND "guest\r"
WAIT "password:" 10
SEND "secret\r"
EXIT
:nolink
ECHO "BBS not reachable"
```

## Building

With z88dk (Docker image `z88dk/z88dk`, the same used for ZMC):

```
esp32c3/wterm/build.sh
```

It puts `WTERM.COM` in `tools/sd/A0/`, from where `tools/prepare_sd.sh`
copies it to the SD card. Built here: 32 097 bytes (sdcc's only warning is
about the signature of `main`, harmless).

## Tests done

On the PC, not on the board: posix RunCPM with the same modem code
(`make posix MODEM=1 build`) and a test BBS on localhost that uses lrzsz's
`sz`/`rz` as the other side (`tests/posix/run_modem.py`, 31 checks):
phonebook and `modem.ini`, dialling, telnet negotiation, 8-bit characters,
capture, YMODEM batch receive and send, XMODEM, XMODEM-1K (also with forced
CRC errors: the blocks are sent again), abort with `^C`, sending text, status,
hang up, raw TCP connection, scripts, DIR/REN/ERA, quit.

On the board (user, phase 7): WTERM with real BBSes (RC-BOX, Vertrauen),
colours and frames; the file transfers have not been tried there yet.

## Licence

MIT (`LICENSE.txt`), © 2026 Paolo Iocco.
