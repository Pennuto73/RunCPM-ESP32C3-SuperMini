# TE with bold keys and Backspace

`TE.COM` on the SD card (`A:`) is the **TE** editor by Miguel García /
FloppySoftware, ANSI terminal version, with two changes:
- the letters and keys to press are shown in **bold** (`ESC[1m` … `ESC[0m`).
  Bold shows in telnet and on the ST7789 (in white); the
  monochrome displays ignore it;
- **Backspace** deletes to the left. The Linux terminal sends DEL (0x7F) for
  Backspace, and in the original TE DEL means "delete to the right". Now DEL
  deletes to the left like Ctrl-H, and the **Delete** key (which sends
  `ESC [ 3 ~`) deletes to the right.

Where bold appears:
- in the menu (`ESC`): **N**ew, **O**pen, **S**ave, save **A**s, **I**nsert,
  **H**elp, a**B**out te, e**X**it te;
- on the bottom line: **ESC** = menu, **ENTER** = continue, **ESC** = cancel,
  and so on;
- in the help (`ESC`, `H`): the key combinations (`^E`, `^B` `S`, …).

The rest of the program is the original: same keys, same files, same
configuration. In the help DelRight is still shown as `^?` (the code the
Delete key produces inside TE).

## Origin and licence

- Source: <https://github.com/MiguelVis/te>, commit
  `95d1d33be82513825bd7d455f0f5af06539a6b9f` (21 June 2023), version
  v1.73 / 20 Nov 2021.
- Licence: GNU GPL version 2 or later (`COPYING.txt`). The changes are under
  the same licence.
- The `TE.COM` that was on the SD card before is identical, byte for byte, to
  the one built from this source without changes: the modification starts
  from exactly that version.

## Files

| File | Contents |
|---|---|
| `te.h` | version `v1.73 + bold keys`, `CRT_CAN_BOLD` (0 by default: the other TE versions do not change) |
| `te_ansi.c` | `CRT_CAN_BOLD 1`, the `CrtBold()` function, DEL → delete to the left, `ESC [ 3 ~` → delete to the right |
| `te_ui.c` | `PutKey()` and `MenuEntry()`, used by the menu, the bottom line and the help |
| `bold_keys.diff` | the changes against the original |
| `COPYING.txt` | the GPL licence text |
| `te.c`, `te_conf.c`, `te_edit.c`, `te_error.c`, `te_file.c`, `te_keys.c`, `te_keys.h`, `te_lines.c`, `te_macro.c`, `te_misc.c`, `tecf.c`, `TE_ANSI.CF`, `make.bat`, `README.MD` | the other files needed for `TE.COM`, identical to the original (same commit) |

So this folder holds the complete source of the `TE.COM` on the SD card, as
the GPL asks. Byte for byte as the original (`.gitattributes`: no line-end
conversion).

## How to rebuild it

It needs the **MESCC** compiler, also by Miguel García, GPL licence:
<https://github.com/MiguelVis/mescc>. Copy into a user area, with upper-case
names:
- from MESCC: `CC.COM`, `CCOPT.COM`, `ZSM.COM`, `HEXTOCOM.COM` and the `*.H`
  files;
- from this folder: all the `*.c` and `*.h` files and `TE_ANSI.CF`;
- `TECF.COM`: from the TE repository, or built from `tecf.c` like the others
  (`make.bat` shows the steps).

Then, in CP/M:

```
CC TE_ANSI
CCOPT TE_ANSI
ZSM TE_ANSI
HEXTOCOM TE_ANSI
TECF PATCH TE_ANSI.COM TE_ANSI.CF
```

and rename `TE_ANSI.COM` to `TE.COM`. The result is 19 584 bytes long.

Checked on RunCPM for Linux:
- the menu, the help and the status lines have the keys in bold;
- a file written, saved under a new name and read back with `TYPE` is
  correct;
- Backspace (DEL) and Ctrl-H delete to the left (the original TE, in the same
  test, deleted nothing with DEL).

The Delete key cannot be tried on RunCPM for Linux: there no `ESC [` sequence
reaches TE whole, not even the arrows of the original TE. It uses the same
mechanism as PgUp/PgDn; to be tried on the board.
