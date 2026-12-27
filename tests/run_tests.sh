#!/bin/sh
# Host-side checks (no hardware needed):
#   1. telnet protocol, HTTP, config.ini and LCD terminal/joystick unit tests (g++)
#   2. posix RunCPM build, SD tree prepared by tools/prepare_sd.sh,
#      scripted session: A> prompt, DIR, Z80ASM, BENCH, BS/DEL, history and
#      arrow keys (built with LINE_HISTORY, as on the ESP32-C3), Ctrl-C, EXIT
#   3. WiFi modem: unit test (fake network), then WTERM.COM in the posix
#      RunCPM against a test BBS on localhost (lrzsz needed: sz and rz)
set -eu

REPO_DIR=$(cd "$(dirname "$0")/.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

echo "== telnet protocol unit test"
make -C "$REPO_DIR/tests/telnet" clean test

echo "== HTTP path unit test"
make -C "$REPO_DIR/tests/http" clean test

echo "== config.ini parser unit test"
make -C "$REPO_DIR/tests/config" clean test

echo "== LCD virtual terminal and joystick unit test"
make -C "$REPO_DIR/tests/display" clean test

echo "== WiFi modem unit test"
make -C "$REPO_DIR/tests/modem" clean test

echo "== speaker unit test"
make -C "$REPO_DIR/tests/sound" clean test

echo "== user GPIO unit test"
make -C "$REPO_DIR/tests/userio" clean test

echo "== Linux .PSG player (tools/psgplay)"
python3 -I "$REPO_DIR/tests/tools/test_psgplay.py" "$REPO_DIR" "$WORK"

echo "== MIDI to PLAY.BAS converter (tools/midi2play.py)"
python3 -I "$REPO_DIR/tests/tools/test_midi2play.py"

echo "== posix build (with the WiFi modem, the speaker and the user GPIO ports, as on the ESP32-C3)"
make -C "$REPO_DIR/RunCPM" posix clean
CFLAGS="-Wall -O3 -fPIC -Wno-unused-variable -DLINE_HISTORY=5" make -C "$REPO_DIR/RunCPM" posix MODEM=1 SOUND=1 GPIO=1 build

echo "== prepare SD tree"
mkdir "$WORK/sd"
"$REPO_DIR/tools/prepare_sd.sh" "$WORK/sd"

echo "== posix session"
python3 -I "$REPO_DIR/tests/posix/run_session.py" "$REPO_DIR/RunCPM/RunCPM" "$WORK/sd"

echo "== sound: BEEP.COM, MELODY.BAS, PLAY.BAS, PSGDEMO.BAS, PLAY3.BAS, PSGPLAY.COM"
python3 -I "$REPO_DIR/tests/posix/run_sound.py" "$REPO_DIR/RunCPM/RunCPM" "$WORK/sd"

echo "== user GPIOs: GPIO.BAS"
python3 -I "$REPO_DIR/tests/posix/run_userio.py" "$REPO_DIR/RunCPM/RunCPM" "$WORK/sd"

echo "== WTERM and the modem against a test BBS"
if command -v sz >/dev/null 2>&1 && command -v rz >/dev/null 2>&1; then
    python3 -I "$REPO_DIR/tests/posix/run_modem.py" "$REPO_DIR/RunCPM/RunCPM" "$WORK/sd"
else
    echo "SKIPPED: lrzsz (sz, rz) not installed"
fi

echo "All host tests passed."
