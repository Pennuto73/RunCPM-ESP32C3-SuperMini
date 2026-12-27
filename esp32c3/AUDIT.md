# Phase 8 – Final audit (closed)

Review of everything the ESP32-C3 port adds or changes compared with the
original RunCPM (last upstream commit `12fc57a`, 20 October 2026): about
7 500 lines of firmware in `RunCPM/`, plus WTERM, the tests and the documents.

Everything here was done **on the PC**: code reading, tests, builds; on the
board only the tests of the WiFi at boot (item 1).

## How

- Code reading, file by file, looking for: buffers and lengths, data coming
  from the network or the SD card, concurrency between the tasks (emulator,
  telnet/WiFi service, display), SD use from a single task, ignored errors,
  memory.
- All the PC tests (`tests/run_tests.sh`), also built with AddressSanitizer
  and UBSan (out-of-bounds accesses, undefined behaviour).
- Fuzzing with random bytes of the parsers that receive data from outside:
  the display's terminal (3 million bytes, ESC sequences included), the
  telnet filters of the console and of the modem and the UTF-8 conversion
  (2 million bytes), HTTP paths (200 000 URLs), `config.ini` and `modem.ini`
  (20 000 random files, rewriting included). No errors.
- All the variants built (Nokia, 128×64, ST7789 at scale 2 and at scale 1
  rotated by 90°, ST7789 without colours, no display, no HTTP, read-only HTTP,
  no modem), without warnings.

## Fixes and tests

1. **WiFi: failed attempts at boot (open since phase 1). Not solved: it is
   the board's radio.** Two hypotheses tried on the board, both disproved:
   - TX power set too late: it is now set before `WiFi.begin()` too, and the
     log shows it (8.50 dBm at every attempt), but the first attempt still
     fails;
   - overlap with the SD start: with the first attempt moved by 3 s, after the
     SD and CP/M have started, 1–2 attempts still fail (`AUTH_EXPIRE`: the
     access point does not answer; `AUTH_FAIL`). The delay is back to 0
     (`WIFI_BOOT_DELAY_MS`), as it does not help.
   What remains is what was known since phase 1: with the SuperMini's antenna
   the access point at −60/−70 dBm sometimes does not hear the authentication
   frames (at 19.5 dBm it does not connect at all, at 8.5 it does but not
   always at the first try). The firmware retries by itself and always
   connects within a few seconds. **Closed as a board limit** by the author's
   decision ("let's close it as a board limit"); the measurement per power
   (how many attempts out of 20 succeed at 7, 8.5, 11, 13 dBm) was not done.

2. **HTTP: requests from other sites (CSRF).** The operations that change the
   SD card (delete, rename, upload) and the display settings did not check
   where the request came from: any web page opened on a PC of the home
   network could send them in the background (for example delete
   `A:PIP.COM`). Now a POST whose `Origin` header is another site gets 403 and
   changes nothing; those from RunCPM's page and those without `Origin` (curl)
   work as before. Tests: `tests/http` (also another port, `Origin: null`,
   upper case).
3. **Display: scrolling n rows at once.** `ESC[nS/T/L/M` did n one-row scrolls
   inside the critical section that updates the virtual screen (interrupts
   off, a single core): up to about 1 ms. Now it is a single memory copy.

## Checked, no problems

- SD from a single task: CP/M, HTTP, `modem.ini` and `config.ini` (saving from
  the page) all run in the emulator task; the cache of open files is closed
  before every HTTP operation and every CP/M operation other than record
  reads and writes.
- Telnet console: bounded input and output buffers, `0xFF` doubled or
  converted to UTF-8 (never `0xFF` in the output), dead clients dropped
  (keepalive and `TELNET_STALL_MS`), the mutex never held during a long wait
  (except the screen redraw when a client attaches, at most 2 s).
- HTTP paths: only `A`–`P`, user areas `0`–`F` and CP/M 8.3 names, no `..` or
  other levels; everything that ends up in the pages goes through
  `htmlEsc`/`urlEnc`; uploads go to a temporary file outside the CP/M drives.
- Modem: AT commands, phonebook and `modem.ini` with checked lengths; the
  telnet filter towards the BBS keeps its answers within the buffer (at most
  28 bytes of 32); one socket at a time.
- `config.ini`: lines too long and wrong values dropped with their line
  number; saving through `CONFIG.TMP`, resumed at boot if interrupted.
- Command history (BDOS 10): lines limited to 128 bytes, split key sequences
  handled.

## Known limits (choices, already documented)

- Telnet and HTTP without a password: trusted home network (the author's
  decision). From the Internet only through a VPN, never with a port forward
  (README §4).
- While the browser downloads or uploads a file, CP/M is paused; with telnet
  connected, HTTP answers 503.
- Cache of open files (it makes writing fast): switching the board off within
  1 s of the last write can lose the last records.
- Deleting or renaming from the browser a file that a CP/M program holds open:
  the program does not notice (README §11: do it from the prompt).
- Modem: looking up the BBS name blocks CP/M until the DNS answers (usually
  under a second); if the WiFi drops during a call the modem gives
  `NO CARRIER`.
- The screen redraw for a telnet client that connects later has no colours.

## Still to try on the board

- Phase 7, test 5 (receiving files from a BBS): postponed by the author.
- 128×64 (ST7565/ST7567) display: never fitted. The ST7789 and the I2C OLED
  were tried on the board after the audit: they work.
- With the SD card out of the slot the error is `0x0C` instead of `0x01`
  (phase 1, low priority).

## Before publishing the project

- ~~`TE.COM` is under the GPL: the complete source must go with the
  binary~~: done, `esp32c3/te/` now holds every file needed.
- ~~`BENCH` (written for the project) has no licence yet~~: done, the
  programs written for the port are MIT like the rest of it (`LICENSE`,
  `.github/README.md`).
- ~~The test documents contain data of the home network~~: done in the
  files (WiFi name and access point MAC addresses removed, IP addresses
  changed to 192.168.1.x, board name `myboard`). The **git history** still
  has them: publish from a fresh history (one commit) or rewrite it before
  making the repository public.
- Upstream's `readme.md` and a `README.md` at the root of the GitHub
  repository clash on Windows/macOS (same name apart from case): the English
  description is therefore in `.github/README.md`.
