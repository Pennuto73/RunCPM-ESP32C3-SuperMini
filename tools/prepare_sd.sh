#!/bin/sh
# Prepares a FAT32 microSD card (or any folder) for RunCPM.
#
#   tools/prepare_sd.sh <mountpoint> [--no-autoexec] [--force]
#
# Creates A/0/ on the card, extracts the RunCPM master disk (DISK/A0.zip)
# into it, adds our programs from tools/sd/A0/ (BENCH, TE with bold keys, ZMC,
# WTERM) and copies an example AUTOEXEC.TXT, config-example.ini (network
# settings, to be renamed config.ini and filled in) and modem-example.ini
# (WiFi modem) to the root of the card. config.ini and modem.ini are yours:
# this script never creates, changes or deletes them.
# Existing files are never overwritten unless --force is given.
#
# Resulting layout (RunCPM convention, user areas are mandatory):
#   <mountpoint>/AUTOEXEC.TXT   optional, one CP/M command line
#   <mountpoint>/config.ini     network settings (yours; example: config-example.ini)
#   <mountpoint>/modem.ini      WiFi modem settings and phonebook (written by
#                               the modem, AT&W/AT&Z; example: modem-example.ini)
#   <mountpoint>/A/0/           drive A:, user area 0 (master disk content)
#   <mountpoint>/B/0/ ...       more drives: create them (or use FORMAT B:)
#   <mountpoint>/A/1/ ... A/F/  user areas 1..15, created on demand by USER n
set -eu

usage() {
    echo "usage: $0 <mountpoint> [--no-autoexec] [--force]" >&2
    exit 2
}

[ $# -ge 1 ] || usage
DEST=$1
shift
AUTOEXEC=1
FORCE=0
for arg in "$@"; do
    case "$arg" in
    --no-autoexec) AUTOEXEC=0 ;;
    --force) FORCE=1 ;;
    *) usage ;;
    esac
done

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_DIR=$(cd "$SCRIPT_DIR/.." && pwd)
ZIP="$REPO_DIR/DISK/A0.zip"
EXAMPLE="$SCRIPT_DIR/sd/AUTOEXEC.TXT"

[ -d "$DEST" ] || { echo "error: '$DEST' is not a directory (is the card mounted?)" >&2; exit 1; }
[ -w "$DEST" ] || { echo "error: '$DEST' is not writable" >&2; exit 1; }
[ -f "$ZIP" ] || { echo "error: master disk not found: $ZIP" >&2; exit 1; }

if command -v findmnt >/dev/null 2>&1; then
    FSTYPE=$(findmnt -n -o FSTYPE --target "$DEST" 2>/dev/null || true)
    case "$FSTYPE" in
    vfat | msdos | fat | "") ;;
    *) echo "warning: '$DEST' is on a '$FSTYPE' filesystem; the card must be FAT32" >&2 ;;
    esac
fi

mkdir -p "$DEST/A/0"

# The zip already contains the A/0/ prefix: extract at the card root.
if command -v unzip >/dev/null 2>&1; then
    if [ "$FORCE" -eq 1 ]; then UZ=-o; else UZ=-n; fi
    unzip -q $UZ "$ZIP" -d "$DEST"
elif command -v python3 >/dev/null 2>&1; then
    python3 - "$ZIP" "$DEST" "$FORCE" <<'EOF'
import os, sys, zipfile
zip_path, dest, force = sys.argv[1], sys.argv[2], sys.argv[3] == "1"
with zipfile.ZipFile(zip_path) as z:
    for info in z.infolist():
        target = os.path.realpath(os.path.join(dest, info.filename))
        if not target.startswith(os.path.realpath(dest) + os.sep):
            sys.exit("unsafe path in zip: " + info.filename)
        if info.is_dir():
            os.makedirs(target, exist_ok=True)
        elif force or not os.path.exists(target):
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with z.open(info) as src, open(target, "wb") as dst:
                dst.write(src.read())
EOF
else
    echo "error: need 'unzip' or 'python3' to extract $ZIP" >&2
    exit 1
fi

# Writes the master disk's copy of A/0/<name> to <out>; fails if there is none.
master_copy() {
    if command -v unzip >/dev/null 2>&1; then
        unzip -l "$ZIP" "A/0/$1" >/dev/null 2>&1 && unzip -p "$ZIP" "A/0/$1" >"$2"
    else
        python3 - "$ZIP" "A/0/$1" "$2" <<'EOF2'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    if sys.argv[2] not in z.namelist():
        sys.exit(1)
    open(sys.argv[3], "wb").write(z.read(sys.argv[2]))
EOF2
    fi
}

# Our own extra programs (tools/sd/A0: BENCH speed test, source and .COM;
# TE.COM with the keys in bold, esp32c3/te/; ZMC, esp32c3/zmc/; WTERM, the
# terminal for the WiFi modem, esp32c3/wterm/). A file of the master disk with
# the same name (TE.COM) is replaced when it is still the master's copy: a
# file the user changed is kept, unless --force.
TMP_MASTER=$(mktemp)
trap 'rm -f "$TMP_MASTER"' EXIT
for f in "$SCRIPT_DIR"/sd/A0/*; do
    [ -f "$f" ] || continue
    t="$DEST/A/0/$(basename "$f")"
    if [ ! -e "$t" ] || [ "$FORCE" -eq 1 ]; then
        cp "$f" "$t"
    elif ! cmp -s "$f" "$t" && master_copy "$(basename "$f")" "$TMP_MASTER" && cmp -s "$TMP_MASTER" "$t"; then
        cp "$f" "$t"
        echo "replaced $t (master disk copy) with tools/sd/A0/$(basename "$f")"
    fi
done

if [ "$AUTOEXEC" -eq 1 ]; then
    if [ -e "$DEST/AUTOEXEC.TXT" ] && [ "$FORCE" -ne 1 ]; then
        echo "keeping existing $DEST/AUTOEXEC.TXT"
    else
        cp "$EXAMPLE" "$DEST/AUTOEXEC.TXT"
    fi
fi

# Network settings example, always up to date (the firmware never reads it).
cp "$SCRIPT_DIR/sd/config-example.ini" "$DEST/config-example.ini"
cp "$SCRIPT_DIR/sd/modem-example.ini" "$DEST/modem-example.ini"
if [ ! -e "$DEST/config.ini" ]; then
    echo "note: no config.ini on the card: rename config-example.ini to config.ini and fill it in"
fi

# Check: CP/M only sees 8.3 upper case names.
BAD=$(find "$DEST/A/0" -type f | sed 's#.*/##' | grep -v -E '^[A-Z0-9$#&@!%()_{}~^-]{1,8}(\.[A-Z0-9$#&@!%()_{}~^-]{1,3})?$' || true)
if [ -n "$BAD" ]; then
    echo "warning: these names are not 8.3 upper case; rename them (CP/M cannot use long names):" >&2
    echo "$BAD" >&2
fi

sync
COUNT=$(find "$DEST/A/0" -type f | wc -l)
echo "SD ready: $COUNT files in $DEST/A/0"
