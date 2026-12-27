# Open points

Working list: decisions to take and things to check on the hardware, with
the history of each test phase. Quotes in brackets are the author's words
(translated). The development history before version 1.0 (the commits of
each phase) is not in this repository: it was published as one commit.

## To decide

1. **HTTP upload (phase 5 of the test plan).** **Decided and done**: the author
   accepted the proposal below ("yes, add the HTTP upload like that").
   Differences from the proposal: lower-case letters in the name become upper
   case instead of being refused; overwriting is confirmed with a form box;
   `HTTP_READ_ONLY` goes back to download only. Tests in `PHASE5_TEST.md`.
   Original text: before, the HTTP server was **read-only**: there was no
   upload. It had been left out on purpose: writing to the SD card while a
   CP/M program has a file open (FCB) can corrupt it. Proposal, if wanted:
   - same rules as the download (only with no telnet client; telnet waits
     during the transfer);
   - writing from the emulator task like the reads (SdFat never from two
     tasks);
   - a page with a `multipart/form-data` form (`POST /A/0/`), 8.3 names only,
     writing to a temporary file renamed at the end of the upload, no
     overwrite without confirmation, a size limit;
   - CP/M paused during the upload (as for the download).
   To be decided before phase 5.
2. **Access "from outside" (phase 1).** Telnet and HTTP have no password (by
   choice, trusted network). Exposing them on the Internet with a port forward
   would give anyone the CP/M session and the SD card. Recommended: a VPN
   (WireGuard/Tailscale on the router or on a PC of the LAN). Alternatively,
   bring back an optional password for telnet.
3. **Does the display window follow the cursor?** At first it did not (moved
   only by the joystick, as specified). Proposed an optional `#define
   DISPLAY_FOLLOW_CURSOR`: the window moves when the cursor leaves the view,
   until the joystick is touched. **Done in phase 2** (on by default).
4. **1x2 px overview**: true to the specification, but consecutive rows of
   capitals merge into blocks. Possible variant: 1 px per character and an
   empty row every two (rows shown apart), or 2 px for capitals only.
5. ~~"CP/M started" log on the serial port~~: done (`CP/M: CCP started`, plus
   a 4 KB USB buffer to see the boot log even when the monitor is opened
   late).
5b. **ST7789 240x240 (GMT130): which default `SCALE`?** Now 2 (console
   120x120, SMALL 30x20). With 1 almost the whole screen is visible (60x24)
   but characters are ~0.6 mm high; with 3 they are large but the window is
   small and there is no overview. To be decided with the module in hand
   (preview in `display_preview.png`).

## To check on the hardware

6. 128x64 display: U8g2 constructor (`DISPLAY_12864_DRIVER`) and contrast
   (`DISPLAY_12864_CONTRAST`) for the real GMG12864-06D module.
7. Nokia 5110: contrast (`DISPLAY_5110_CONTRAST`). Orientation checked in
   phase 2: on the PCB it reads the right way up at 0°, so no
   `DISPLAY_ROTATE_*` is on (it used to be `_180`, wrong). For the ST7789 on
   wires the right rotation must be chosen among 0/90/180/270. Joystick tried
   by the author: axes swapped (right → view up, up → right), so now
   `JOY_SWAP_XY` + `JOY_INVERT_X`, confirmed in phases 2 and 3.
8. Display reset on GPIO9 (open drain): does the display always start? RST
   level after boot.
9. Joystick: centre measured at start-up, direction of the axes
   (`JOY_SWAP_XY` and `JOY_INVERT_X` on since phase 2, see 7), spurious steps
   from ADC noise with the WiFi on, ADC saturation towards 2.9 V. **Checked in
   phase 3**: centre 2346/2290, noise below 100 points even with telnet
   active, no spurious step, full range 0..4095 on both axes.
10. GPIO2 (SW) strapping pin: no boot problem with the joystick connected and
    the lever at rest. **Checked in phase 3** (normal start without touching
    the button).
11. SPI shared by the SD card and the display between two tasks: no SD error
    with the display updating continuously (long `DIR`s, `PIP` of large files,
    HTTP downloads).
12. CPU load of the display on the emulation and on telnet (continuous
    output).
12b. ST7789 without CS (`DISPLAY_TYPE_ST7789`), wired SCL→GPIO20, SDA→GPIO6,
    RES→9, DC→21: does it start? SPI mode 3 accepted, `DISPLAY_ST7789_INVERT`
    right, highest stable clock (`DISPLAY_ST7789_SPI_MHZ`, default 27), no
    "broken" picture after much SD traffic (spurious pulses on GPIO20 when the
    clock moves between GPIO4 and GPIO20), SD card always working.
12c. **Seen in step zero (phase 1)**: with no microSD card in the slot, `SD:
    init failed (error 0x0C, data 0xFF)` instead of the expected `0x01`. 0x0C
    = CMD18: something answered like a card at initialisation, then the read
    failed. To be understood with the card inserted: SD module (buffer on MISO
    with no card), noise on MISO, `SDMHZ`. Useful test: `-DSDMHZ=4` with no
    card, and note whether the code changes. With the card inserted (2 GB
    FAT16) the SD card works at 20 MHz: the anomaly concerns the empty slot
    only, low priority.
12d. **Marginal WiFi (phase 1)**: at 19.5 dBm it does not connect (reason 2),
    at 8.5 dBm it does but `ping` gives 6.7% loss and 4–135 ms (average 50):
    telnet very slow and `output stalled`. To try: 11 and 15 dBm, the board
    near the router, a less crowded WiFi channel; if it stays like this, the
    SuperMini's antenna (a known problem of some batches). IP changed at a
    reconnection (192.168.1.155 → .161): DHCP reservation on the router or
    `NET_STATIC_IP`. After the firmware with the scan log: the home network
    has **two** APs (AP 1 on channel 6 −71 dBm, AP 2 on
    channel 1 −86 dBm) and the first attempt had gone to the weak one (reason
    2, RSSI −84), the second to the good one (−65). Added the choice of the AP
    at every attempt and roaming with a weak signal (README §4): to be checked
    on the board, also moving it around the house during a telnet session.
12e. **Very slow second telnet session (phase 1)**: first session at an
    acceptable speed, then leaving with an MBASIC program running and coming
    back: very slow. Main hypothesis: with the firmware without roaming the
    board may have reconnected to the weak AP (channel 1, −86 dBm) and never
    gone back to the good one; to be confirmed with the `telnet: client …
    connected` lines (now with AP and channel) and `telnet: session …` (new),
    and with `BENCH` in the two sessions. To rule out: a program printing
    non-stop (there is no key echo until the program reads the keyboard).
12f. **Phase 1 log with roaming**: right AP chosen (AP 1, −69 dBm); after
    a single `AUTH_FAIL` on it the firmware had moved to the far AP (−85 dBm,
    `AUTH_EXPIRE`): fixed, now the strong one is tried again if the
    alternative is more than 10 dB weaker. With RSSI −60/−63 dBm, though,
    telnet has stalls of 0.5 to 10 s and the WiFi drops (`MISSING_ACKS`,
    `NOT_AUTHED`): the board transmits too weakly (8.5 dBm) for the access
    point. Added the serial commands `tx <dBm>` / `wifi` to try higher powers
    once connected (PHASE1_TEST §2). The telnet session now survives a short
    WiFi drop (before: `dropped (send error)`).
12g. **`tx` test (phase 1)**: once connected every power works, 19.5 dBm too
    (the limit is only in connecting). Telnet stalls: 11 dBm 0.6–1.4 s, 13 dBm
    up to 10 s, 15 dBm 1.9 s, 17 and 19.5 dBm none (one BENCH run per value).
    Now the firmware connects at 8.5 dBm and switches to 19.5 dBm
    (`WIFI_TXPOWER_CONNECTED`); impression of use (not measured): smoother,
    with rare short interruptions. To be confirmed with a long session, the
    pause count of the `telnet: session` line and the BENCH and ping figures.
12h. **5-hour test (phase 1, update 2 firmware, `tx 19`)**: MBASIC printing
    non-stop (`PRINT A: A=A+1: GOTO 10`) over telnet for 5 hours: no hang, no
    WiFi drop, no telnet close, the program still counting. About 85 network
    pauses between 0.5 and 2.8 s (one every 3–4 minutes) and 3 of about 7.5 s,
    RSSI between −62 and −71 dBm. The values (1–1.5 s, 2–2.7 s, 7.5 s) look
    like the ESP32's TCP retransmission times, which grow at every attempt.
    Two possible causes, to be told apart: (a) lost WiFi packets, (b) the PC's
    terminal not keeping up (TCP window full). Test: the same stream received
    with `nc 192.168.1.161 23 > /dev/null` (no terminal) and `ping` in
    parallel.
12i. **Test with `nc` (phase 1, update 4: 8.5 dBm to connect, then 19.5
    dBm)**: same MBASIC program, stream received with `nc … > /dev/null` for
    779 s, 1 474 787 bytes (about 1.9 KB/s, the limit is MBASIC's speed, not
    the network): **0 pauses over 200 ms**, the longest 90 ms. Ping in
    parallel: 700/700, average 6.3 ms, maximum 42 ms. Telnet session with a
    terminal of 61 s: 0 pauses. The pauses of the 5-hour test probably came
    from the PC's terminal (to be confirmed: the same stream for 15 min in the
    terminal with this firmware). The WiFi is fine.
12j. **BENCH on the board (phase 1, update 4)**: CPU 12.42 equivalent Z80 MHz
    (3.1 times a 4 MHz Z80); console 34 334 bytes/s (36 times a 9600 baud
    terminal); read 16.9 KB/s; **write 64 KB in 85.6 s = 0.75 KB/s**, slower
    than a floppy (BENCH did not print the value beyond 65 s: fixed). Cause:
    the original RunCPM opens and closes the file for every 128-byte record,
    and every close rewrites data and directory on the SD card. Added the
    cache of open files (README §6) and the data check in BENCH. **Measured
    (update 5)**: write 100.15 KB/s (from 0.75, about 130 times; 20 times a
    floppy), read 234.43 KB/s (from 16.9, about 14 times), data read back
    correct; CPU 12.48 MHz, console 29 739 bytes/s. Copying with `PIP` works
    (copied program run).
12k. **Phase 1 checklist (update 5)**: OK copy with PIP, second telnet client
    taking over, `TE` editor, `Z80ASM`, `EXIT` and restart with a key. Left:
    `ASM` + `LOAD`, access point off for ~30 s (the telnet session must
    survive).
12l. **Overnight test (update 5, MBASIC counting over telnet)**: session of
    35 174 s (9 h 46 min), 81 613 610 bytes sent, 3 pauses over 200 ms, the
    longest 1 469 ms, minimum RSSI −73 dBm. Program still running, coming back
    with telnet worked. Heap at start-up 108 364 free, 102 460 minimum; after
    643 min (`wifi` command, client connected) 97 512 free, largest block
    81 908, but **minimum 37 240**: at some point ~65 KB more than at start-up
    were used, then given back (no visible leak). Cause unknown; since phase 2
    the firmware writes `heap: min free down to …` with the context (client,
    output stopped by the network) every time the minimum drops by 8 KB.
    Two things only in the logs, fixed in the same update:
    - after an `AUTH_FAIL` on the good AP the log says `joining AP 7C:…:91`
      but the board connected to AP 1. Cause seen in the source of core
      4.0.0 (`STA.cpp`, `first_connect`): at the first error the core retries
      by itself, once, the AP of the previous configuration, racing with our
      choice. Good outcome, misleading log; the `WiFi: AP …` line after
      `connected` reports the real AP;
    - the `dropped` line written during the restart from `EXIT` reports `RSSI
      0 dBm` (WiFi already off).
12m. **Memory with telnet (phase 2, Nokia display on, MBASIC counting)**: at
    start-up 96 696 free (about 12 KB less than phase 1 without display).
    With the client connected `free now 70 012` (−26 KB); during a network
    pause (`output blocked`) the minimum dropped to **24 016** after 1 minute,
    then the memory comes back (61 712 free right after). In the night without
    the display the minimum was 37 240: the peak use is similar (~72 KB), the
    base changes. Hypothesis, not verified: data waiting for acknowledgement
    in the TCP stack (lwIP, `TCP_OVERSIZE_MSS`: each small segment takes a
    ~1.5 KB buffer, up to 16) and in the WiFi driver queues during the pause.
    The lwIP and driver settings are compiled into the core and cannot be
    changed from the sketch; on the firmware side the number of small
    segments can be reduced. To be studied with measured tests; so far no
    hang or restart seen.
12n. **4-hour test (phase 2, window following the cursor, Nokia)**: session of
    14 132 s, 28 180 438 bytes, 1 pause over 200 ms (1 255 ms), minimum RSSI
    −67 dBm; display and telnet aligned, prompt at the bottom. Memory: the
    minimum (31 500) was reached in the first minute, around the first network
    pause, and in 4 hours it did not drop by another 8 KB; 88 008 free at 0
    min and 87 416 at 235 min with the client connected: no leak. For now
    point 12m stays an initial peak, not a growth. Seen in all the latest
    boots: the first attempt on the good AP ends with `202 AUTH_FAIL`, the
    second on the same AP succeeds (the `WIFI_AP_SKIP_DB` rule retries it
    instead of moving to the weak AP). It costs a couple of seconds at boot;
    cause unknown (perhaps the AP still remembers the old association after
    the restart). See phase 8: closed as a board limit.
12o. **Phase 2 checklist (Nokia, window following the cursor)**: OK tests 0
    (prompt at the bottom), 2 and 3 (corners), 4 (real time), 6 (rotation,
    corrected to 0°). Test 7 (fonts) postponed by the author, SMALL already
    chosen. Test 5, `BENCH` with the display on, a single run each:

    | | Phase 1 (upd. 5) | Phase 2 |
    |---|---|---|
    | CPU | 12.48 MHz | 12.16 MHz |
    | Write | 100.15 KB/s | 92.88 KB/s |
    | Read | 234.43 KB/s | 237.03 KB/s |
    | Console | 29 739 B/s | 23 598 B/s |
    | Data | read back correctly | read back correctly |

    SD card and display on the shared bus do not disturb each other. CPU −3%
    and write −7% fit the display task on the single core; the console
    already varies by itself from run to run (34 334 and 29 739 B/s without
    display), so the −21% cannot be put down to the display with a single
    measurement.
12p. **Button = toggle (phase2g update)**: confirmed by the author, also going
    back to the whole prompt after a horizontal move; in the log all the
    expected transitions (`follows the cursor`, `back where you left it`,
    `joystick used`). First start of that test: difficult WiFi (`202
    AUTH_FAIL`, `15 4WAY_HANDSHAKE_TIMEOUT`, `2 AUTH_EXPIRE`, connected after 4
    attempts), then a second start without the ROM lines or `Rebooting`: it
    was a manual reset by the author (confirmed). Memory with MBASIC over
    telnet: minimum 55 788 at 1 min, 46 580 at 6 min, 33 568 at 22 min, then
    steady until 81 min; 84–87 KB free. Same picture as 12n: peaks during
    network pauses, no growth.
12q. **17-hour test (phase 2 firmware, compiled BASIC over telnet, new FAT32
    SD card 3840 MB)**: no restart (uptime 1024 min). Sessions: 4 304 s /
    10.2 MB / 31 pauses (max 2 430 ms, RSSI down to −70); 9 677 s / 29.2 MB / 2
    pauses (max 2 444 ms); then many short sessions from a third client
    (192.168.1.129): normal closes, `send error 104` (connection reset by the
    client) and one close for `output stalled` after 30 s (client no longer
    reading): expected behaviour. Memory: minimum **25 136** at 104 min, right
    after a 2.4 s pause; 89 796 free at 1024 min, no growth. Hypothesis on the
    peak (not verified): up to 16 TCP segments of ~1.6 KB in the lwIP stack
    (about 26 KB) plus up to 32 WiFi driver transmit buffers (about 51 KB)
    during the pauses: a ceiling of about 77 KB, consistent with the ~72 KB
    seen. Possible reduction on the firmware side: telnet output buffer from
    256 bytes to one MSS (1 436), so fewer small segments; to be tried while
    measuring the minimum.
    **Tried** (zip `prova_buffer`): `TELNET_OUTBUF_SIZE` 1436 and
    `TELNET_LINE_FLUSH` 0. Before, each line left at once as a packet of its
    own; now it is sent when the buffer is full, after 20 ms or before waiting
    for a key. Minimums seen with the old firmware, all with a program
    counting over telnet: 37 240 (10 h), 31 500 (4 h), 33 568 (81 min), 25 136
    (17 h), 24 016, 22 856 (about 1 h, with a 14.8 s stall). The minimum
    depends on the worst stall of the test, so it must be compared with the
    `telnet: output blocked` lines. To go back: `TELNET_OUTBUF_SIZE` 256 and
    `TELNET_LINE_FLUSH` 1 in `network_config.h` (same firmware as before,
    checked: same binary size).
    **Result** (over 9 hours, compiled BASIC over telnet, no restart): minimum
    **50 672**, with network stalls up to 7 095 ms and several of 2.2–2.4 s.
    When the client connects the minimum drops to 58 720 as before (55 720);
    the stalls then take about 8 KB, against about 30 KB with the old firmware
    (25 136 after a 2.4 s stall, 22 856 after one of 14.8 s). A single test,
    but consistent with the hypothesis: the margin grows by about 25 KB. It
    stays the default.
12r. **Ctrl-C does not stop `CONTA.COM` (compiled BASIC)**: in CP/M 2.2 (and
    in RunCPM, "raw" console) Ctrl-C interrupts only the CCP, line input and
    the programs that read the keyboard; the compiled loop never reads it.
    Added `TELNET_BREAK_MS` (2000): a Ctrl-C not read for 2 s ends the program
    at its next console write (warm boot). **Confirmed by the author** with
    `CONTA.COM`; it does not cover programs that do not write to the console.
    The author's choice about the display freezing during network pauses: it
    stays like this (CP/M waits for telnet, no line lost).
13. From README §12: watchdog during long programs without I/O, WiFi
    stability of the SuperMini (`WIFI_TXPOWER`), SD card at 20 MHz on the
    shared bus (`SDMHZ`), steady-state heap, special keys over telnet, HTTP
    behaviour with browsers.

## Agreed test plan (mail "prompt test RunCPM")

Phases in sequence; the next one starts only after confirmation:
1. RunCPM core, SD card and telnet (with the display disconnected:
   `DISPLAY_CONSOLE` commented out), instructions in `PHASE1_TEST.md`:
   **closed** on the author's confirmation (update 5). Not tried and left so:
   `ASM` + `LOAD`, access point off for ~30 s with telnet open (see 12k).
2. **Closed** on the author's confirmation (phase2g update). Not tried and left
   so: `PIP` of a large file with the display on (test 1, start messages
   without a client and telnet aligned with the display, confirmed after
   closing), test 7 (fonts: SMALL chosen, the others when the author wants).
   Display, top-left corner = (0,0) of the `vterm`, real-time update, then
   rotation and fonts; instructions in `PHASE2_TEST.md`. First flash: it
   works; rotation corrected to 0° (12m for the memory); joystick with
   swapped axes, fixed and confirmed. At the author's request the window now
   follows the cursor from boot until the joystick is used
   (`DISPLAY_FOLLOW_CURSOR`); each press of the button, short or long,
   switches between the chosen position and the cursor, the same on all
   displays. The overview, according to the author, is not needed on such
   small displays: it stays in reserve behind `DISPLAY_OVERVIEW` (commented
   out).
3. **Closed** on the author's confirmation. Joystick in normal mode (axes,
   swap/inversions, dead zone, speed); instructions in `PHASE3_TEST.md`,
   serial command `joy` for the measurements. No value changed. First round
   (centre 2346/2290):
   - test 1: normal start.
   - Tests 2 and 3: noise at rest 89/92 and 76/89 points, also with telnet
     counting, 0 spurious steps; the margin up to 800 is about 9 times.
   - Test 7: range 0..4095 on both axes. The short side (X towards 4095)
     reaches 1749 from the centre, beyond the fast threshold 1600.
   - Test 10: 10 presses, 10 alternating changes in the log, none lost or
     doubled.
   - Test 5 to be repeated on its own: the 27 steps counted include other
     moves made between the two `joy`s.
   - Tests 4, 6, 8 and 9: the author's judgement is missing.
   - The author: "all the joystick tests satisfy me" (4, 6, 8, 9 included; 5 was
     not repeated on its own). No value to change.
   - Network in the same round: a 14.8 s telnet stall, the longest so far; no
     WiFi disconnect. Heap minimum 22 856 bytes, the lowest so far, then
     84 128 free again.
4. Overview (`DISPLAY_TYPE_12864`, or `DISPLAY_TYPE_ST7789` with `SCALE`
   1–2) — **in reserve**: the code stays behind `DISPLAY_OVERVIEW` (commented
   out; long press, 128x64 and ST7789 only), the author does not plan to use
   it; it is tried only if one of those displays is fitted.

The ST7789 display (third type, added after the plan) is tried in phases 2–4
like the others, changing only the `#define` and the wiring (README §3).

5. **Closed** on the author's confirmation ("yes, close phase 5 and move to
   6"). HTTP download and upload on the SD card (point 1); instructions in
   `PHASE5_TEST.md`. The download had never been tried on the board.
   - First round on the board (`RunCPM_fase5_completo.zip`): fine download,
     upload of text and programs, 2 MB uploaded and downloaded again
     identical, same name with and without the box, invalid names, telnet
     connecting during an upload, upload to B: (folder `b/0`). Upload of
     25 670 bytes in 501 ms (about 50 KB/s). To do: files over 8 MB and an
     interrupted upload.
   - Added at the author's request ("yes, with boxes and confirmation. add
     rename too") **delete and rename** from the file list, always with a
     confirmation page (README §11). Tested on the PC with a simulated SD card
     and WebServer (`tests/http/test_http_ops.cpp`, 74 + 7 checks); to be
     tried on the board (tests 11–18). Cost: +6.3 KB of flash.
   - Second round on the board (`RunCPM_fase5b.zip`, Huge APP scheme): the
     author reports "everything works, delete and rename too".
   - On the author's question the recommended partition scheme becomes **Huge
     APP** (3 MB for the program, no OTA, which the firmware does not use):
     the firmware goes from 95% to 39% (README, "Partitions").
6. **Closed** on the author's confirmation ("yes, close phase 6"). **Network
   settings in `config.ini`** in the root of the SD card (the author's idea,
   approved): SSID, password, network name, fixed IP, then possibly a fixed
   access point, telnet port, HTTP mode. Read only at start-up (SD card
   before the WiFi). `wifi_secrets.h` becomes optional and stays the fallback
   if `config.ini` is missing, wrong or does not connect; the log shows the
   wrong line. Not reachable over HTTP nor from CP/M. It changes the rule
   "password only in the .h": the author approved.
   **Network settings only** (the author's request): phonebook, scripts and the
   settings of the modem and of the communication program go into another
   `.INI` file.
   The author's advice (after phase 5): the title of the HTTP pages, then fixed
   "RunCPM", must be the network name taken from `config.ini` (then
   `NET_HOSTNAME`); the same name must be used wherever it appears (DHCP,
   mDNS, log).
   **Done** (tests in `PHASE6_TEST.md`): `config.ini` with `ssid`,
   `password`, `hostname`, `ip`/`gateway`/`subnet`/`dns`, read by
   `net_config.h` (tested on the PC, 51 checks) before the WiFi; the network
   name applies to DHCP, mDNS, log and page title. `wifi_secrets.h` optional,
   only in the sketch folder (with `__has_include` the builder no longer
   looks for it in the libraries folder: tried with arduino-cli); if both are
   there and differ, after `WIFI_FALLBACK_FAILS` (5) failed attempts the
   other one is tried. Example `config-example.ini` on the SD card;
   `config.ini` is the author's (it holds the password): never created, changed
   or sent.
   Cost: +5.5 KB of flash.
   - First test on the board (test 2, `hostname = myboard`): `config.ini`
     read, WiFi from `config.ini`, `mDNS: myboard.local`, telnet connected;
     the SD card read before the WiFi and then again by RunCPM works (`SD: OK`
     after `config: config.ini read`). No fallback in the log: either
     `wifi_secrets.h` has the same WiFi, or it is not compiled (test 1 tells).
     At boot the first attempt still ends with `AUTH_FAIL` and the second
     succeeds, as in phase 5 before `config.ini`: to be looked at in phase 8.
   - Tests 1 (no `config.ini`: WiFi from `wifi_secrets.h`, name `runcpm`)
     and 3 (fixed IP 192.168.1.161 from `config.ini`, name `myboard`): fine
     from the logs. `wifi_secrets.h` is compiled (it is in the sketch folder)
     and has the same data as `config.ini`. `AUTH_FAIL` at the first attempt
     with `wifi_secrets.h` too. Test 6 (no SD card): fine according to the
     author ("it is exactly as you told me"). Tests 4, 5 and 7: the author "takes
     them as good", without logs. So not seen on the board: the wrong lines
     (4) are covered by the PC tests; the switch to the fallback WiFi (5) is
     tested only in builds; the build without `wifi_secrets.h` (7) only with
     arduino-cli.
6b. **Settings from the web page** (the author's request during phase 6: "on
   the home web page give me the possibility to set the contrast and rotate
   the display … and of course the configuration must stay saved"). To do
   after phase 6. To be decided with the author where to save it: a second
   `.ini` in the root of the SD card (as asked for the phonebook and the
   modem: "for the phonebook and the rest, use a new ini") or the board's NVS
   memory. **Decided by the author**: "use the same config.ini adding more
   entries. it is part of the configuration. The phonebook instead you will
   put somewhere else". `config.ini` therefore becomes the configuration file
   (network and display); the modem's phonebook goes elsewhere.
   **Closed** on the author's confirmation ("yes, close phase 6b and move to
   7"). Done (`PHASE6B_TEST.md`): `contrast` and `rotation` keys in
   `config.ini`, a *Display* box on the home page, saving that rewrites only
   those lines (through `CONFIG.TMP`), the joystick lever turns with the
   display. Tested on the PC: reading and rewriting `config.ini`
   (`tests/config`), the page and the requests (`tests/http`, with simulated
   display and save functions), the rotation of the lever (`tests/display`).
   Built for Nokia, 128×64, ST7789 (also at 90°), no display, read-only and no
   HTTP, without warnings. Not tried on hardware: the effect of `setContrast`
   and `setDisplayRotation` on the panel, the real write to the SD card.
   Together: in the start banner the lines `ESP32-C3 port by Paolo Iocco` and
   `telnet, LCD, HTTP, config.ini` (the author's request: "shouldn't the part
   we made be added and credited too?"; the name was chosen by the author: "put
   by Paolo Iocco").
   Also in the same flash, the author's requests ("I'd like a command to leave
   telnet (e.g. quit?) and a helper at the prompt that, if I press the up
   arrow, offers me one at a time the last (up to 5?) commands"): the `QUIT`
   command of the internal CCP (closes the telnet client, CP/M carries on)
   and, in BDOS line input, arrows/Home/End/Delete and a history of 5
   commands at the prompt (`LINE_HISTORY`). Tested on the PC with the posix
   build (`tests/posix/run_session.py`: recall, current line given back with
   ↓, editing with ← and Delete, Home, lone ESC, `ESC O A`, bell beyond the
   fifth). Tests 8 and 9 of `PHASE6B_TEST.md`: **fine on the board**
   according to the author (`QUIT`: closes, CP/M carries on, screen redrawn,
   HTTP available again; history, ↓ down to the current line, editing, arrows
   and Delete also in PIP/ED/DDT; then also confirmed the bell beyond the
   fifth command, ↑ ringing in PIP, `QUIT` in the list of `?`).
   Tests 1–7 (display from the web page), the author's results on the board: 1
   (banner and *Display* box), 2 (contrast), 3 (rotation 180° with the
   lever), 4 (settings after reset, lines written in `config.ini`) and 6
   (page with telnet connected) fine. 5 (wrong values written by hand) not
   tried: covered only by the PC tests (`tests/config`). 7 not redone ("done
   before for the ini, I don't expect news"): creating `config.ini` from the
   save when it is missing and the error with a write-protected card remain
   tested on the PC only.
7. **Closed** on the author's confirmation ("let's move to 8"), with test 5
   (receiving files) to be done later on a real BBS; tests 6, 7 and 8 on the
   PC only. **WiFi modem for BBSes** (the author's idea, approved):
   - firmware: a Hayes modem on two Z80 I/O ports (data and status,
     `_HardwareIn`/`_HardwareOut` hooks): `ATDT host:port`, `+++`, `ATH`,
     `ATZ`, `ATE`, `ATV`, `ATI`, answers `CONNECT`/`NO CARRIER`/`ERROR`,
     telnet protocol towards the BBS (transparent for binary transfers);
   - a CP/M communication program written by us (the author: "write it yourself
     if you can match a qterm"), with QTERM's functions: terminal with a menu
     key, XMODEM (checksum, CRC, 1K) and YMODEM batch send and receive,
     capture to file, sending text files, a phonebook with redial (in its own
     `.INI` in the **root** of the SD card, **not** in `config.ini`: the
     author's decisions; CP/M does not see the root, so the firmware reads it
     and the program gets it from the modem with AT commands, like the stored
     numbers of real modems), login scripts, disk commands (dir, delete,
     change drive and user), half duplex, hang up. Source and `.COM` ready;
     tests on the Linux version of RunCPM against reference implementations
     (lrzsz).
   **Done, to be tried on the board** (`PHASE7_TEST.md`, README §14):
   - the modem in `RunCPM/modem_core.h` (+ `modem_net.h`, `modem_port.h`), on
     with `WIFI_MODEM` (default). Four ports instead of two: 10h status like
     a 6850, 11h data, 12h lines (carrier, on line, DTR to hang up), 13h a
     hundredths counter for the programs' timeouts. More AT commands than
     planned: phonebook (`AT&Z`, `ATDSn`), `AT&W`/`AT&F`/`AT&V`, `ATO`,
     `ATS7`/`ATS12`, `ATNET0` for raw TCP, `A/`, numeric answers;
   - settings and phonebook in **`modem.ini`** in the root (a name chosen by
     me, it can be changed), written by the modem changing only its own
     lines; example `modem-example.ini`;
   - the **WTERM** program (a name chosen by me, it can be changed),
     `esp32c3/wterm/`, `A:WTERM.COM`, MIT licence in the author's name: all the
     functions listed above; Kermit and ZMODEM are missing (QTERM has no
     ZMODEM either). QTERM itself was not adapted to the ports;
   - tested on the PC only: the modem with a fake network and SD card (109
     checks), WTERM in the posix build against a test BBS with lrzsz (31
     checks, also forced CRC errors and abort with `^C`). All the variants
     built, also without the modem. Cost: 14 KB of flash, 5.5 KB of RAM.
   - after the author's tests with BBSes (Vertrauen): CP437 frames in telnet
     (UTF-8) and on the display; then, at the author's request, on the display
     the ANSI sequences that were missing (`ESC[s/u`, `E/F`, `X`, `S/T`, `b`,
     …), colours (negative on the monochrome displays, real colours on the
     ST7789) and the VT100 graphics set (ZMC's frames). Tested on the PC only
     (tests and previews); then also the scrolling region and the BBSes'
     control strings. On the board the author reports: ZMC "works", Vertrauen's
     animations "now look right" (Nokia).
8. **Closed** on the author's confirmation ("yes, close phase 8"): the test
   plan is over. **Final audit**: review of the code added or changed
   compared with the original RunCPM (commit `12fc57a`), concurrency between
   the tasks, memory, HTTP security, `AUTH_FAIL` at boot, open points,
   documents, licences. Results in `AUDIT.md`: three fixes (WiFi TX power set
   before `WiFi.begin()`, HTTP POSTs from other sites refused, display
   scrolling in a single copy). The first did not remove the failed attempts
   at boot, nor did a first attempt delayed by 3 s (tried on the board): they
   remain a limit of the SuperMini's radio, the firmware connects anyway
   within a few seconds. Closed as a board limit (the author's decision).

## After the test plan (the author: "another open point we close bit by bit")

9. **More displays** (the author's modules, photos): the GMT130 1.3" ST7789
   240×240 (already supported, to be tried on the board); a Heltec 0.96" 128×64
   I2C OLED (controller not printed, SSD1306 assumed); a red 2.4" 240×320 SPI
   TFT with CS, touch and SD slot, KMRTM24024-SPI (controller not printed,
   ILI9341 assumed). Agreed order: ST7789 test → OLED → 2.4". Board file: a
   wiring line next to each display type (the author's request).
   - 2.4" 240×320: **set aside** by the author ("too bulky for the board I
     have"); it would need the colour driver extended to a rectangular panel
     with CS and an ILI9341 init.
   - ST7789 GMT130: **works on the board** with the existing code
     (`DISPLAY_TYPE_ST7789`, SCALE 2, 27 MHz, `DISPLAY_ST7789_INVERT`): the
     author, "it works superlatively. readable and in colour: magnificent".
     This also closes 12b (no CS, clock moved to GPIO20) as far as this test
     goes.
   - OLED: **done and working on the board** (`DISPLAY_TYPE_OLED_I2C`, SDA →
     GPIO20, SCL → GPIO21, SSD1306 driver, address 0x78). The author: "it works,
     the prompt shows, everything shows". The module is a two-colour one
     (yellow top band, blue below: fixed in the glass), not all blue.
   - 1.44" TFT "SPI 128*128 V1.1" (the author's photo: pins VCC GND CS RESET A0
     SDA SCK LED; controller not printed, ST7735S assumed, the usual one on
     these modules): `DISPLAY_TYPE_ST7735`, on the Nokia's pins (it has a
     CS), same colour drawing as the ST7789 (`display_st7789.h`, now for
     both). Built; the page mode checked on the PC at 128×128 (576 cases with
     the ST7789's, no difference). **To be tried on the board**: offsets
     (`DISPLAY_ST7735_X/Y_OFFSET`, 2/1 by default), colour order (BGR by
     default) and inversion may need changing.
     Board: the author's module shows only vertical bands with the ST7735S
     init; the author thinks it is an ILI9163C. Added `DISPLAY_ST7735_ILI9163`
     (my_display.h): minimal ILI9163C init (COLMOD 16 bit, gamma curve 3,
     MADCTL), offsets 0/32 by default. **Works on the board** (the author
     changed only the offset in my_display.h), rotated 180 degrees from the
     web page and saved as st7735.rotation (per-display settings checked).
     The joystick was mirrored after the rotation: it turned with the
     display, as if the whole board were turned. Now it stays as on the
     PCB by default (the rotation puts right a module mounted another way);
     JOY_FOLLOWS_ROTATION for the old behaviour.
     Then, at the author's request, the ILI9163C became a display type of
     its own: `DISPLAY_TYPE_ILI9163`, settings `DISPLAY_ILI9163_*` (font,
     SPI clock, offsets, RGB, inversion), `ili9163.*` in config.ini, its
     block in the board file. `DISPLAY_ST7735_ILI9163` is gone (a compile
     error says what to write instead).
9b. **Display settings per display type in `config.ini`** (the author: the
   same SD card goes into boards with different displays): keys
   `<display>.contrast`, `.rotation`, `.fg`, `.bg` with `nokia`, `12864`,
   `oled`, `st7789`, `st7735`; the firmware takes its own display's lines,
   then the old keys without a name, then the board file. Colours by name,
   `0xRRRR` or `#RRGGBB`; the web page also sets the colours of the colour
   displays and saves only its display's lines. Host tests (parser, save,
   web page) passed, all variants built; **to be tried on the board**.
9c. **`my_display.h`** (the author: every update put the Nokia back in the
   board file, and once a build took the zip's board file instead of the
   edited one): the display choices go in `RunCPM/hardware/esp32/my_display.h`,
   read by the board file if it exists and never part of an update; the boot
   log says `settings from my_display.h` or `the board file`. Built and
   checked in the binaries: without the file (Nokia), with it (ST7789,
   ST7735), choice in the board file, the same type in both, two different
   types (error).
9d. **No display type = no display** (the author): `DISPLAY_CONSOLE` is
   set by the board file only when a `DISPLAY_TYPE_…` is chosen; with none
   the firmware is built without display and joystick, console on telnet
   only (it was: none = Nokia 5110). Logged at boot.
9e. **Speaker** (the author: GPIO3 and GPIO10 are free, generic SuperMini
   project): GPIO10 (`SPEAKER_PIN`), LEDC PWM timed by an esp_timer; BEL =
   1000 Hz for 0.1 s; Z80 ports 14h-18h (frequency, duration that queues a
   note, free places, stop/busy), a 63-note queue; `BEEP.COM` (source
   `BEEP.Z80`) and `MELODY.BAS` on the SD. Host: unit test of the queue and
   ports, posix build with the ports writing the notes to a log, scripted
   session (Z80ASM BEEP, BEEP with every kind of argument, MELODY in
   MBASIC). Built with cores 3.3.12 and 4.0.0. Then, at the author's
   request, a software volume on port 18h (0-255, PWM duty from a square
   wave down to 1/1024: amplitude (v/255)^2; `BEEP Hz cs volume`).
   **Works on the board with a passive piezo** (100 ohm on GPIO10; the log
   says `sound: speaker on GPIO10, Z80 ports 14h-18h`). The 8 ohm speaker
   with the BC337 is still to be tried.
9g. **YM2149 / AY-3-8910 emulation** (the author: three voices with effects;
   MSX ports chosen; asked whether an SN76489 would be cheaper: no, the cost
   is the sample engine, the same for both, and the envelope is optional).
   `sound_core.h`: YM2149 (three tones, noise LFSR, 32-level envelope with
   the 16 shapes, mixer, logarithmic levels) on ports A0h-A2h, clock 1789773
   Hz; four note queues (voice 0 = the beeper as before: BEL, BEEP, MELODY,
   PLAY; voices 1-3 = channels A-C), voice select and hold/go on port 19h,
   per-note volume (0-15 or 16 = envelope on voices 1-3). `sound_port.h`:
   gptimer interrupt at 22222 samples/s, LEDC 10-bit PWM at 78 kHz on
   GPIO10, timer stopped after 0.25 s of silence. `PSGDEMO.BAS`. Host: unit
   test (55 checks: tone pitch, levels, mixer, noise, every envelope shape
   and speed, the longest envelope period, queues driving the registers,
   three voices ending on the same sample, hold, stop, BEL), posix session
   (BEEP/MELODY/PLAY unchanged, PSGDEMO register writes and canon). Built
   with cores 3.3.12 and 4.0.0. **To try on the board**: the sound, the CPU
   load of the interrupt while playing, WiFi/telnet unaffected.
   Then `PLAY3.BAS` (three-voice music strings, MSX-style, tagged lines A:/B:/
   C:, V/S/M, exact running time per voice) and `midi2play.py --voices`
   (exact lengths on a 1/192 grid). Host: PLAY3 example and a test file in
   the posix session, midi2play unit checks. Not known yet: whether MBASIC
   on the board keeps the queues fed in dense passages (a few notes a second
   needed; 63 places per voice of lead).
9k. **Broken cluster chains on the SD** (the author: cards good with f3,
   formatted, after days of use fsck found broken chains; D.COM, only ever
   read, was damaged). Code review: no SD writes at an idle prompt; the
   display and the SD never share the bus at once (SPI transaction mutex);
   HTTP runs in the emulator task (no concurrent SdFat access) and closes
   the file cache before touching files. Found: SdFat's SPI CRC was off, so
   a garbled bit (jumpers, 20 MHz, shared bus) could write a sector to a
   wrong address silently. Now `build_opt.h` -DUSE_SD_CRC=2 (checked in the
   binary: SdFat's CRC table is linked), card errors logged with a count.
   The author's IDE has "SdFat - Adafruit Fork" 2.3.103, whose card class has
   sdError() where Greiman's SdFat 2.3.0 has error(): the first build failed
   there; now a small template picks the one that exists. Built with both
   libraries (core 3.3.12, the author's board options): no warning, CRC table
   linked in both.
   **To watch on the board**: errors in the log, fsck after days of use.
9o. **Freeze package** (`RunCPM_completo_freeze.zip`, published as version 1.0): the
   author, on the board: "everything works". The 8 ohm speaker is now on the
   board, with a BC337, 1 kΩ on the base and 68 Ω in series on 3V3: it
   plays, quieter than wanted (5V instead of 3V3 changed little, as
   expected: about +4 dB); advice given: 15 Ω on 3V3 (about +10 dB,
   calculated) with a 1/2 W resistor and a 220–470 µF capacitor, watching
   the log for brownouts and SD errors. The user GPIOs (9h) work on the
   board ("ok, it works"). Documentation reviewed (`.github/README.md`,
   `hardware/README.md`, this file's §9) and the EasyEDA project linked:
   <https://oshwlab.com/paolo.iocco/project_hsazzzwu>.
9n. **Code review before the freeze** (the author: "check all the code"): the
   whole port reviewed against upstream. Fixed: the halt loop (after EXIT)
   and the HTTP server drove the LED pin directly, ignoring disk_led = off
   and the level a program set on port 1Ah; both now go through diskLed().
   Built with both SdFat libraries and both cores; host tests pass.
9m. **A 32 GB card that does not answer** (the author: FAT32, same files as
   the working cards; other 32 GB cards work in the same board). Log: `SD:
   init failed (error 0x01, data 0xFF)` = SD_CARD_ERROR_CMD0: no answer to
   the first command (CMD0 at 400 kHz, retried for 2 s; MISO stays high).
   That is before any file system, CRC or SDMHZ setting: the card does not
   speak SPI mode (or not reliably). The halt message said "files written:
   safe to power off" also in this case: now "the SD card did not answer".
   **Solved**: the microSD-to-SD adapter was faulty; with another adapter
   the card works. (Error 0x01 with data 0xFF = nothing on MISO: check the
   contacts and the adapter first.)
9l. **EXIT as the safe point to power off** (the author will EXIT before
   switching off): the halt now closes the file cache explicitly (a .SUB
   with a write and then EXIT left the last file open) and says it is safe.
   **tools/psgplay** for Linux: .PSG files through sound_core.h to aplay or a
   WAV (host test: length, pitch, 60 Hz, errors).
9j. **PSGPLAY.COM** (the author: a player for .PSG files): Z80 assembler,
   reads the file sequentially, frames timed by one-frame pauses on voice
   0. SNDH files need a 68000 emulation (not on the Z80); YM files are LHA
   compressed and interleaved by register (a PC converter to .PSG would be
   the way, not done). Host: assembled by Z80ASM in the posix session,
   played test files. **To try on the board with real .PSG files.**
9i. **DC guard on the sound output** (after the hardware review before the
   freeze: no series capacitor in this stage, so a constant PSG level is
   direct current, up to ~120 mA and ~0.5 W in the 33 ohm). A loud output
   that stays the same for 50 ms is faded to 0 (`SOUND_DC_GUARD_MS`). Host
   test: constant level faded, back when moving; the 27 Hz tone, a quiet
   level and the 20 Hz beeper untouched. Hardware advice given: 10 k base to
   GND, a 1 W resistor or this guard, optional speed-up capacitor; the
   author's 1 k base resistor is fine (forced beta ~48).
9h. **User GPIOs** (the author: GPIO8 a programmable output, GPIO3 input/
   output; the disk LED stays and lives together with the program, with a
   config.ini key and a web form to unhook it). Ports 1Ah-1Dh
   (`userio_core.h`): GPIO8 level; GPIO3 mode (input, pull-up, pull-down,
   output, analog raw, analog millivolts), level, analog reading low/high
   byte. The disk LED goes back to the program's level after each access;
   `disk_led = off` / the "Disk LED" form unhooks it. `GPIO.BAS`. Host: unit
   tests (ports, config key, web form in the four HTTP builds), posix
   session with simulated pins. Built with cores 3.3.12 and 4.0.0. **To try
   on the board.**
9f. **A board unreachable on the network** (after the speaker firmware):
   associated to the AP with its static IP, but no ARP answer from any
   device. Excluded one by one on the board: the speaker code
   (`SPEAKER_PIN -1` = same binary size as the working 20-Dec firmware),
   the name (back to `myboard`), the SD/config.ini (swapped: the working
   board's SD did not help on it, its SD worked on another board), the
   flash contents (full erase). A new ESP32-C3 module works: the module
   (or the router's handling of its MAC) was the cause, not the firmware.
   Shortly before, the SD's VCC had been wired to GND by mistake. Then the
   old module, with the Arduino SimpleWiFiServer example (DHCP), works on
   the same network (LED switched from a browser): the module is NOT
   faulty. Not yet checked: our firmware on it with `ip = dhcp` (the
   difference from the example is the static IP .161, which works with the
   new module's MAC); if it works, the network ties the old MAC to another
   address (an old DHCP lease, or the repeater learning MAC-IP pairs), and a
   fixed address assigned by the Fritz!Box is the clean way. Left by the
   author for a later project.
   On the way, a bug was found and fixed: the speaker block of the board
   file came before my_display.h, so `SPEAKER_PIN -1` there had no effect.
10. **SD card hot swap** (the author: today CP/M hangs if the card is removed).
   The socket's card-detect contact is not wired (header: GND, 3V3, 5V, CS,
   MOSI, SCK, MISO, GND), so removal and insertion must be found from the
   errors and a periodic check. Plan: fail fast while the card is missing,
   remount when it is back, drop (not close) the files kept open for the old
   card, Ctrl-C at the prompt as on a real CP/M disk change; remove the card
   only at the prompt with the LED off. To do after the displays.
11. **Memory during BBS calls** (closed, see the end): during calls to Vertrauen the lowest free
   heap fell to 536 bytes (old firmware, ST7789 SCALE 2) and to 1596 bytes
   (page-mode firmware), then came back to ~50 KB: a peak of ~50 KB that
   comes and goes. Without calls the minimum stays at 36–45 KB. Cause not
   known yet. Candidate, not proven: data the program has not read yet, kept
   by lwIP in the WiFi packets it came in (the modem stops reading when its
   2 KB buffer is full). Step 1, done at the author's request: diagnostics in
   the log (README §8 and §14): the reason of the last reset and the crash
   summary from the coredump partition at boot; failed allocations; during a
   call, the lowest free heap with what was waiting at that moment (bytes
   unread in the socket, in the modem buffer, telnet output), a line at once
   below 16, 8 and 4 KB, a summary at the end of the call. Board result
   (call to Vertrauen): allocator minimum 132 bytes, 43 failed allocations of
   2312 bytes (a WiFi receive buffer), modem buffer full and 3–5 KB unread
   in the socket. Reading: lwIP keeps each received WiFi packet (no copy in
   this core, `CONFIG_LWIP_L2_TO_L3_COPY` off) until the program reads it;
   32 buffers × 2312 ≈ 74 KB, the drop seen. The old coredump in that log
   (loopTask, PC 0) came from the previous firmware and cannot be decoded
   without its `.elf`.
   Step 2, tried and withdrawn: `modem_lwip.h` copied the packets at once
   into an 8 KB buffer and gave the TCP window back only as the program
   read (`NETCONN_NOAUTORCVD`). On the board (call to Vertrauen) the heap
   still fell to 1296 bytes with 49 failed allocations of 2312 bytes, and
   when the BBS closed the board crashed in lwIP (`assert failed:
   netconn_free … PCB must be deallocated outside this function`, in the
   close with the heap nearly empty). So the reading above was wrong or
   incomplete: the unread data of the modem's socket is not (or not alone)
   what fills the heap. Back to the sockets (`modem_net.h`), which ended
   the calls without crashing.
   Step 3, done: better diagnostics, in the service task: right after a
   failed allocation, and at the lowest free heap of a call, a picture of
   every TCP connection read under the lwIP core lock (unread, send queue,
   out of order, refused, window), with the modem buffer and the telnet
   output; the log formatted on the stack.
   Board results: (a) call with telnet: lowest 3072, 4 failed allocations
   of 2312 bytes; at the failure lwIP held little (BBS connection: 153 bytes
   unread, 1 refused; telnet: 16 pbufs, 3.2 KB unacknowledged). (b) telnet
   closed right after CONNECT: lowest 564 in the first seconds of the call
   (BBS's first screens), with the telnet output almost empty (43 bytes);
   nothing more in 4 minutes without telnet. So neither the PC traffic nor
   lwIP's queues: the WiFi driver's receive buffers (dynamic, 2312 bytes
   each, up to 32 = ~74 KB with the core's settings) during the BBS's burst
   of small packets. (c) The author changed the core (WiFiGeneric.cpp,
   `cfg.dynamic_rx_buf_num` 32 -> 16): no failed allocation, lowest 12220,
   41 KB in 43 s (same speed). Cause confirmed.
   Step 4, done: `WIFI_RX_BUFFERS` (network_config.h, default 16): the
   firmware starts the WiFi itself with that many receive buffers before
   the core does; with ESP-IDF 5.x (core 3.x) the core's second
   esp_wifi_init() returns ESP_OK and keeps it. ESP-IDF 6 (core 4.x) refuses
   a second init, so there the core's 32 stay (logged). Built with cores
   3.3.12 and 4.0.0. **Checked on the board** (core 3.3.12, its file back
   to 32): `WiFi: 16 receive buffers (WIFI_RX_BUFFERS)` in the log, call to
   Vertrauen with telnet and several screens: no failed allocation, lowest
   free heap 21296 (was 132-3072), 42 KB in 47 s. **Closed.**

Outside the plan, at the author's request: **TE with bold keys and a Backspace
that deletes to the left** (`esp32c3/te/`, `tools/sd/A0/TE.COM`). Bold shows
in telnet and, in white, on the ST7789 (checked on the board by the author); not on the monochrome
displays (the author does not want it there); reverse video shows everywhere
(in negative on the monochrome displays). Tested on RunCPM
for Linux, except the Delete key (to be tried on the board). Turbo Pascal:
highlighting to be set in `TINST` (README §6).
Added at the author's request **ZMC** (file manager, MIT licence,
`esp32c3/zmc/`), built with z88dk; tested on RunCPM for Linux except the keys
with `ESC` (arrows, F1…F10), to be tried on the board.
