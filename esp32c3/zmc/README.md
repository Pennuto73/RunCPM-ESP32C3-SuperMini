# ZMC – Z80 Management Commander

`ZMC.COM` on the SD card (`A:`) is a two-panel, Norton Commander style file
manager for CP/M by Volney Torres, Martin Homuth-Rosemann and Steven Hirsch.
It is built here from the source, unchanged.

## Origin and licence

- Source: <https://github.com/lu1pvt/zmc-cpm>, commit
  `332d91c87e28c9d483c7647e02c2dc71aa306631` (2 June 2026), version
  1.3-rc.
- Licence: MIT (`LICENSE.txt`, a copy of the project's).
- Built with z88dk v27777 (Docker image `z88dk/z88dk`, the same as the
  project's workflow), with the project's `Makefile`: `make`. The result is
  25 670 bytes. The `zmc.com` in that repository is 25 042 bytes: it comes from
  an older build and is not the one used here.

## Use

`ZMC` at the prompt. The default terminal is VT100/ANSI, the telnet one: no
configuration files are needed.

| Key | Function |
|---|---|
| arrows up/down, `^E`/`^X`, `^R`/`^C` | move in the list, page up/down |
| `TAB` | switch panel |
| space | select files for a multiple copy or delete |
| `F1` or `ESC` `1` | help |
| `F3` or `ESC` `3` | view the file |
| `F4` or `ESC` `4` | hex dump |
| `F5` or `ESC` `5` | copy to the other panel's drive: the file under the cursor at once, the selected files after a Y/N confirmation |
| `F8` or `ESC` `8` | delete (asks Y/N) |
| `F10`, `ESC` `0` or `ESC` `ESC` | quit |

Commands can also be typed on the bottom line (`A>`): `B:` (change the active
panel's drive), `HELP`, `VIEW`/`TYPE`, `DUMP`, `COPY`, `DEL`, `EXIT` (or
`QUIT`).

Without function keys, quit with `ESC` `ESC`, `ESC` `0`, or by typing `EXIT`
and Enter. `^Q` does not quit: it starts `^Q^S` (first file) and `^Q^D` (last
file), and on its own waits for the next key.

The panel borders use the VT100 graphics characters (`ESC ( 0`): lines in
telnet, and now on the LCD too (they used to show as the letters `l q k x`,
because the display did not handle the graphics set). The bar of the selected
file (reverse video) is drawn in negative on the display, grey on the ST7789.
Checked on the PC: the real output of ZMC in the Linux build, drawn by the
display code. On the board, after the change, the author reports: "zmc works".

## Checked on RunCPM for Linux

- `ZMC --CONFIG`: CP/M 2.2, 80×24, up to 652 files per panel.
- File list with sizes, help (`HELP`), viewing a text file (`VIEW`), changing
  the second panel's drive (`B:`), copying from A: to B: with `COPY` (the
  content arrives unchanged, padded to 128 bytes like every CP/M file),
  back to the prompt with `EXIT`.
- Not tried there: the keys that start with `ESC` (arrows, F1…F10). On RunCPM
  for Linux `ESC` sequences do not reach programs whole (TE has the same
  problem); on the board they do. To be tried on the board.
