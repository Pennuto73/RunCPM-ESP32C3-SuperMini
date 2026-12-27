# Phase 5 – Files over HTTP: download, upload, delete, rename

Goal: take files from and put files on the SD card from the browser, without
removing the card, without risk for the files and without disturbing telnet.
The download was already there, but had never been tried on the board: it is
tried here together with the upload. After the first round of tests delete
and rename were added (§3b). Move on to phase 6 (`config.ini`) only after
confirmation.

Upload rules (details in README §11):
- CP/M 8.3 names only; lower case becomes upper case;
- at most 8 MB;
- only into a user area that already exists;
- the file gets its name only once all of it has arrived;
- a file with the same name is replaced only by ticking the box;
- it works only with no telnet client connected, and CP/M is paused during
  the transfer.

## 1. What is in the zip

### Second round: `RunCPM_fase5b.zip`

It contains what changed since flashing `RunCPM_fase5_completo.zip`:

- `RunCPM/http_files.h`: delete and rename from the file list (boxes,
  *Delete...* and *Rename...* buttons, confirmation page).
- `tools/build_esp32c3.sh`: Huge APP partition scheme.
- Documentation: this file, `README.md` (§11 and "Partitions"), the open
  points, `esp32c3/zmc` notes (how to quit without function keys); PC tests in
  `tests/http/`.

**Before uploading**, in the IDE: *Tools → Partition Scheme → Huge APP (3MB
No OTA/1MB SPIFFS)*. At the end of the build the IDE must say about `Sketch
uses 1258… bytes (39%) … Maximum is 3145728 bytes`. With the default scheme it
would be 95%: it works all the same, but little room is left for the next
phases (README, "Partitions").

At boot the log must say:

```
[RunCPM] http: file server on port 80, download, upload, delete, rename (only while no telnet client)
```

### First round: `RunCPM_fase5_completo.zip`

It contained everything that had changed since the test of the 1436-byte
telnet buffer: the complete sketch with the upload, `TE.COM` and `ZMC.COM` for
the SD card, the test files in `prova_fase5/` and the documentation.

## 2. Preparation on the PC

The test files are in the zip's `prova_fase5/` folder:

| File | Contents |
|---|---|
| `prova.txt` | the line `prova upload` (13 bytes) |
| `grande.bin` | 2 000 000 random bytes |
| `lungo.bin` | 7 000 000 zero bytes |
| `troppo.bin` | 9 000 000 zero bytes |
| `nome lungo.txt`, `abcdefghi.txt` | copies of `prova.txt` with non-CP/M names |

In the browser the address is `http://runcpm.local/` or
`http://192.168.1.161/`. The server answers only **with no telnet client
connected**: close telnet before the tests, except where stated otherwise.
CP/M must be at the `A>` prompt.

## 3. Tests

Result of the first round: tests 1–6, 9 and 10 done and fine, and the
comparison of test 4. Still to do: 7 and 8, then the new ones of §3b (11–18).

1. **Browsing and download.** Open `http://runcpm.local/`, then `A:`, then
   `user 0`. Download `STAT.COM`. The size of the downloaded file must be the
   one in the list. In the log: `http: 192.168.1.100 /A/0/STAT.COM`.
2. **Uploading a text file.** At the bottom of the A: user 0 list choose
   `prova.txt` and press *Upload*. Expected: the page `PROVA.TXT saved in A:
   user 0, 13 bytes.` and in the log `http: upload A/0/PROVA.TXT, 13 bytes in
   … ms`. Then over telnet: `TYPE PROVA.TXT` shows `prova upload`.
3. **Uploading a program.** On the PC rename the downloaded `STAT.COM` to
   `stat2.com` and upload it. Over telnet: `STAT2` must work like `STAT`.
4. **Large file, integrity.** Upload `grande.bin` (2 MB). Note the time in ms
   from the log. Then download `GRANDE.BIN` from the browser and compare it on
   the PC. On Windows, in the command prompt: `fc /b grande.bin GRANDE.BIN`
   (it must say there are no differences; if the browser saved the file in the
   same folder under another name, use that name). On Linux: `cmp grande.bin
   GRANDE.BIN` (no output means identical).
5. **Same name.** Upload `prova.txt` again **without** ticking the box.
   Expected: the page `PROVA.TXT already exists …. Nothing changed.`, in the
   log `refused: the file exists`. Change `prova.txt` on the PC (with Notepad,
   write `seconda versione` in place of the text) and upload it **with** the
   box ticked. Expected: `(old file replaced)` in the page and in the log.
   `TYPE PROVA.TXT` shows `seconda versione`.
6. **Invalid names.** Upload `nome lungo.txt` and `abcdefghi.txt`: both
   refused with `not a CP/M 8.3 name`. Press *Upload* without choosing a file:
   `no file chosen`. No new file in `DIR`.
7. **Too large.** Upload `troppo.bin` (9 MB). Expected in the log `refused: …
   more than 8388608`. The browser may show the page with the reason or a
   connection error: both are fine. No `TROPPO.BIN` in `DIR`.
8. **Interrupted upload.** Upload `lungo.bin` (7 MB) and, while the browser
   shows the progress, close the browser tab. Expected in the log, within a
   few seconds: `upload A/0/LUNGO.BIN aborted after … bytes, nothing saved`.
   No `LUNGO.BIN` in `DIR`. Then telnet must connect normally.
9. **Telnet has priority.**
   - With telnet connected reload the list page: expected `a telnet session
     is active, HTTP is paused`.
   - Close telnet, start uploading `lungo.bin` and, while the file travels,
     connect with telnet. Expected: telnet shows `HTTP file transfer in
     progress, telnet starts when it completes...`, then `transfer complete,
     telnet session starting.` and the CP/M prompt. In the log `telnet:
     client … waiting for the HTTP transfer to end`.
10. **Drive B: with a lower-case folder.** Upload `prova.txt` to B: user 0 (the
    `b/0` folder created by Linux). Over telnet `DIR B:` shows `PROVA.TXT`.

## 3b. Delete and rename

Telnet closed, CP/M at the prompt, the A: user 0 list open in the browser.
After each button the page shows the result and the *back to the list* link.

11. **List.** In front of each file there is a box; below the list there are
    *Ticked files:* with the *Delete...* and *Rename...* buttons, and further
    down the usual upload form.
12. **Rename.** Upload `prova.txt` (tick *replace* if it is already there).
    Tick `PROVA.TXT` and press *Rename...*: the page offers `PROVA.TXT` in a
    field. Write `test.txt` and press *Rename*. Expected: `PROVA.TXT renamed
    to TEST.TXT.` and in the log `http: renamed A/0/PROVA.TXT to TEST.TXT`.
    Over telnet: `TYPE TEST.TXT` shows the same content as before. Then close
    telnet.
13. **Rename refused.** Again from *Rename...* on `TEST.TXT`:
    - new name `STAT.COM`: `STAT.COM already exists. Nothing changed.` (and in
      the log `refused: the name exists`);
    - new name `nome lungo.txt`: `… is not a CP/M 8.3 name …`;
    - two boxes ticked and *Rename...*: `Tick exactly one file …`;
    - no box ticked and *Rename...* (or *Delete...*): `No file ticked …`.

    In every case `DIR` does not change.
14. **Cancel.** Tick `TEST.TXT`, press *Delete...*: the page lists `TEST.TXT`
    and asks `Delete 1 file from A: user 0? This cannot be undone.` Press
    *Cancel*: back to the list, `TEST.TXT` is still there and the log has no
    `delete` line.
15. **Deleting several files.** Upload `prova.txt` again. Tick `PROVA.TXT` and
    `TEST.TXT`, *Delete...*, then *Yes, delete*. Expected: `PROVA.TXT
    deleted`, `TEST.TXT  deleted`, `2 of 2 deleted.`; in the log `http: delete
    A/0/PROVA.TXT: deleted` and the same for `TEST.TXT`. `DIR` no longer shows
    them.
16. **Reload.** On the result page of test 15 press *Reload* in the browser
    (confirm sending the form again). Expected: `not found` for both and `0 of
    2 deleted.`; nothing changes.
17. **Telnet has priority.** Open the list in the browser, then connect with
    telnet and, without reloading, tick a file and press *Delete...*.
    Expected: `a telnet session is active, HTTP is paused.`; the file stays.
18. **Cleaning up from the browser.** Close telnet. In A: user 0 tick
    `STAT2.COM`, `GRANDE.BIN` and the other files uploaded in the tests
    (`MC.COM` if you do not need it) and delete them with *Delete...* → *Yes,
    delete*. In B: user 0 delete `PROVA.TXT`. The list page must match `DIR`.

## 4. What to send me

- The serial log from start-up to the end of the tests (the `http:` and
  `telnet:` lines).
- OK or what is wrong for each test (7, 8 and 11–18).
- The IDE line with the sketch size (`Sketch uses …`).
- If the browser shows something strange (blank page, error), the text you
  see.
