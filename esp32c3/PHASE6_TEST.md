# Phase 6 – Network settings in `config.ini`

Goal: change the WiFi, the network name and the IP address by writing a text
file on the microSD card, without rebuilding. `wifi_secrets.h` becomes
optional and acts as a fallback. Details in README §4. Move on to the next
phase only after confirmation.

Rules in short:
- `config.ini` in the root of the SD card, read at every boot before the
  WiFi;
- keys `ssid`, `password`, `hostname`, `ip` (`dhcp` or an address),
  `gateway`, `subnet`, `dns`; comments with `;` or `#` at the start of a line;
- a wrong line is reported in the log with its number and skipped;
- what is missing from `config.ini` stays as in `network_config.h`;
- the network name (`hostname`) is used for `name.local`, DHCP and the title
  of the web pages;
- if the WiFi of `config.ini` does not connect after 5 attempts, the one of
  `wifi_secrets.h` is tried, and the other way round.

## 1. What is in the zip

`RunCPM_fase6.zip` contains what changed since flashing `RunCPM_fase5b.zip`:

- `RunCPM/net_config.h` (new): reading `config.ini`.
- `RunCPM/console_telnet.h`: reads `config.ini` before the WiFi, fallback
  WiFi, network name taken from there.
- `RunCPM/network_config.h`: `wifi_secrets.h` optional (only in the sketch
  folder).
- `RunCPM/http_files.h`: the page title is the network name.
- `SD/config-esempio.ini` (now `config-example.ini`): commented example, to
  copy to the root of the microSD card.
- `tools/sd/config-esempio.ini`, `tools/prepare_sd.sh`,
  `tools/build_esp32c3.sh`; PC tests in `tests/config/` and `tests/http/`.
- Documentation: this file, `README.md` (§4), the open points.

Your `wifi_secrets.h` stays where it is and keeps working, **if it is in the
sketch folder** (`RunCPM/wifi_secrets.h`). If instead it is in the Arduino
libraries folder, it is no longer read (README §4): move it next to
`network_config.h`.

Before uploading: *Partition Scheme: Huge APP* as in phase 5.

## 2. Tests

After every change of `config.ini`: take out the microSD card, edit the file
on the PC, put the card back and press RESET. The serial log is needed in all
the tests.

1. **Without `config.ini`.** Upload the firmware with the usual SD card.
   Expected in the log, before the `WiFi:` lines:
   ```
   [RunCPM] config: no config.ini in the SD root
   [RunCPM] config: WiFi "…" from wifi_secrets.h
   [RunCPM] config: hostname runcpm, IP from DHCP
   ```
   Telnet and the browser work as before. The browser tab's title is `runcpm
   drives`, then `runcpm A: user 0`.
2. **Network name.** Copy the example to the root of the SD card as
   `config.ini`. Remove the `;` in front of `ssid`, `password` and `hostname`
   and write your WiFi and `hostname = runcpm2`. Expected in the log:
   `config: config.ini read`, `config: WiFi "…" from config.ini` (no fallback,
   if it is the same as the one in `wifi_secrets.h`), `config: hostname
   runcpm2, IP from DHCP`, then `mDNS: runcpm2.local`. `telnet runcpm2.local`
   and `http://runcpm2.local/` work, and the page title is `runcpm2 …`. The
   old `runcpm.local` no longer answers.
3. **Fixed IP.** Add `ip = ` a free address of your network (e.g.
   `192.168.1.170`) and `gateway = ` the router's. Expected `config: hostname
   runcpm2, static IP 192.168.1.170, gateway …, subnet 255.255.255.0, dns …`
   and `WiFi: connected …, IP 192.168.1.170`. Telnet to the address works.
   Then put back `ip = dhcp`.
4. **Wrong lines.** Add at the end:
   ```
   hostname = run_cpm
   ip = 192.168.1.300
   porta = 23
   riga senza uguale
   ```
   Expected: a `config: config.ini line N: …` line for each, with its number;
   the rest applies (WiFi connected, name `runcpm2` from the good line, DHCP).
   Then remove these lines.
5. **Fallback WiFi.** Write a wrong password in `config.ini`. Expected:
   `config: WiFi "…" from config.ini, reserve "…" from wifi_secrets.h`, some
   `WiFi: disconnected (reason … AUTH_FAIL …)`, then `WiFi: 5 failed attempts,
   now trying "…" from wifi_secrets.h` and the connection (`connected to "…"
   (wifi_secrets.h)`). Note how long it takes. Then put the right password
   back.
6. **No SD card at boot.** Take out the microSD card and press RESET.
   Expected `config: SD card not readable at boot` and a connection with the
   WiFi of `wifi_secrets.h`; the rest as always without an SD card.
7. **Optional: without `wifi_secrets.h`.** Rename `RunCPM/wifi_secrets.h` to
   `wifi_secrets.h.bak`, rebuild and upload: the build must succeed and, with
   a correct `config.ini`, the WiFi connects. Without `config.ini` the log
   must say `config: no WiFi network: …`. Then give back the name
   `wifi_secrets.h`.

## 3. What to send me

- The serial log from start-up for each test (the `config:`, `WiFi:` and
  `mDNS:` lines are enough).
- OK or what is wrong for each test; for test 5 the time until the
  connection.
