# Phase 6b – Display contrast and rotation from the web page

Goal: set the display's contrast and rotation from the HTTP server's home
page, with the settings saved in `config.ini` and read again at every boot.
Details in README §4 ("Display from the web page"). Move on to the next phase
only after confirmation.

Rules in short:
- two new keys in `config.ini`: `contrast` (0–255) and `rotation` (0 or 180
  on the Nokia);
- *Apply and save* changes the display at once and rewrites only those two
  lines in `config.ini`: comments, password and everything else stay as they
  are;
- if one of the two lines is missing, it is added at the end; if `config.ini`
  is missing, it is created;
- the joystick lever turns with the display;
- like the rest of the HTTP server, the page answers only while no telnet
  client is connected.

## 1. What is in the zip

`RunCPM_fase6b.zip` contains what changed since flashing `RunCPM_fase6.zip`:

- `RunCPM/http_files.h`: the *Display* box on the home page and its answer.
- `RunCPM/console_telnet.h`: reads `contrast` and `rotation` at boot, saves
  `config.ini`, recovers an interrupted save.
- `RunCPM/net_config.h`: the two new keys and the rewriting of `config.ini`.
- `RunCPM/display_term.h`, `RunCPM/joystick_core.h`: rotation and contrast
  changed while running, rotated lever.
- `RunCPM/RunCPM.ino`: the `ESP32-C3 port by Paolo Iocco` lines in the start
  banner.
- `RunCPM/ccp.h`, `RunCPM/cpm.h`, `RunCPM/console_telnet.h`,
  `RunCPM/hardware/esp32/esp32_c3_supermini.h`: the `QUIT` command and the
  command history with the arrows (tests 8 and 9).
- `SD/config-esempio.ini` (now `config-example.ini`): with the two new keys
  (commented out).
- `tools/sd/config-esempio.ini`; PC tests in `tests/config/`,
  `tests/display/`, `tests/http/`, `tests/posix/`, `tests/run_tests.sh`.
- Documentation: this file, `README.md` (§4, §7, §11, §13), the open points.

Your `config.ini` and your `wifi_secrets.h` are not in the zip and stay as
they are. The firmware rewrites `config.ini` only when you press *Apply and
save*, and only the `contrast` and `rotation` lines. If you like, make a copy
on the PC before the test.

Build and upload as for phase 6 (same board, **Huge APP**).

## 2. The tests

Each test needs the serial log (Serial Monitor at 115200), as in the previous
phases. No telnet client connected during the tests from the web page.

### Test 1 – The banner and the page

1. Start the board and connect with telnet: in the banner, below Krzysztof
   Klis's line, there are `ESP32-C3 port by Paolo Iocco` and `  telnet, LCD,
   HTTP, config.ini`.
2. Close telnet and open `http://runcpm.local/` (or your hostname, or the
   IP).
3. At the bottom of the page there is the **Display (PCD8544 84x48, saved in
   config.ini)** box with the contrast (128 to start with) and the rotation
   (0 or 180, 0 selected).

### Test 2 – Contrast

1. Set the contrast to 100 and press *Apply and save*.
2. The display changes at once. The page answers `Display: contrast 100,
   rotation 0 degrees. Saved in config.ini.`
3. In the log: `http: display contrast 100, rotation 0 degrees, saved in
   config.ini` and `Display: rotation 0 degrees, contrast 100`.
4. Try a few values (for example 60, 160) to find the most readable one and
   leave that. If the display turns all black or blank, the value is too high
   or too low: go back to 128 from the page.

### Test 3 – Rotation and lever

1. Choose rotation 180 and press *Apply and save*: the text turns upside
   down.
2. Turn the board so that the display reads the right way up and move the
   lever: right must move the view to the right, up upwards, as at 0°.
3. Set it back to 0 from the page.

### Test 4 – Saved in `config.ini`

1. Set a contrast other than 128 (for example 110) and rotation 180.
2. Press the board's reset: the display starts with the chosen contrast and
   rotation already. In the boot log: `Display: rotation 180 degrees,
   contrast 110`.
3. Switch off, take out the microSD card and open it on the PC: `config.ini`
   has the lines `contrast = 110` and `rotation = 180`; all the other lines
   (comments, ssid, password, hostname, ip) are as before. If the lines were
   missing, they are at the end of the file.
4. Put the SD card back. If you like, set the rotation back to 0 from the
   page.

### Test 5 – Wrong values written by hand

1. With the PC, write `rotation = 90` and `contrast = 300` in `config.ini`.
2. Start: the log reports the two lines with their numbers, for example
   `config: config.ini line 7: contrast: a number 0-255, ignored` and
   `config: config.ini line 8: rotation 90 does not fit the PCD8544 84x48
   display (0 or 180), ignored`. The display starts with the build settings.
3. From the page choose valid values and save: the two wrong lines are
   replaced.

### Test 6 – Telnet connected

1. Connect with telnet, then reload the home page in the browser: it answers
   `RunCPM: a telnet session is active, HTTP is paused.` and the display does
   not change.

### Test 7 – Write-protected SD card or no `config.ini` (optional)

- Without `config.ini` (rename it on the PC, for example to `config.bak`):
  saving creates a `config.ini` with a comment line and the `contrast` and
  `rotation` lines. The WiFi then comes from `wifi_secrets.h`. At the end put
  your file back.
- With the SD card's write-protect switch (if the adapter has one; many
  microSD readers ignore it): the page says `Applied, but NOT saved in
  config.ini: …`, the display changes all the same and goes back as before at
  reset.

### Test 8 – `QUIT`

1. Connect with telnet and at the prompt type `QUIT` and Enter.
2. `Bye. CP/M keeps running: telnet again to come back.` appears and the
   telnet client closes. In the serial log: `telnet: client … dropped (QUIT
   command)`.
3. Open `http://<hostname>/` in the browser: it answers (telnet is no longer
   connected).
4. Reconnect with telnet: the screen is redrawn with the `Bye…` and the `A0>`
   prompt, CP/M was not restarted (no boot in the serial log).
5. `?` also lists `QUIT`.

### Test 9 – Command history and arrows

At the `A0>` prompt:

1. Type one after the other `DIR *.COM`, `TYPE INFO.TXT`, `USER 0`, `DIR
   PIP.COM`.
2. Press **↑** once: `DIR PIP.COM` appears. **↑** again: `USER 0`, then `TYPE
   INFO.TXT`. Enter: it runs it.
3. Press **↑** six times in a row: after the fifth oldest command the bell
   rings (or the terminal flashes) and the line stays the last one shown.
   Clear the line with Ctrl-U.
4. Type `DIR X` without Enter, press **↑** and then **↓**: `DIR X` comes back.
5. Type `DIR PX.COM`, with **←** move the cursor onto the `X`, press
   **Delete**, type `IP`, Enter: it lists `PIP.COM`.
6. **Home** and **End** move the cursor to the start and end of the line.
7. Inside a program (for example in `PIP`, at its `*` prompt) **↑** does not
   recall the CCP commands: the bell rings. Leave PIP with Enter on an empty
   line.

If an arrow writes characters like `[A` instead of moving, tell me which
terminal you use (PuTTY, Windows Terminal, Windows or Linux `telnet`): it
sends a sequence I did not expect.

## 3. What to send

For each test: done/not done, and the piece of log if something does not go
as written. For test 2, the contrast you found best (I can make it the
starting value).
