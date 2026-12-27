#!/bin/sh
# Builds RunCPM for the ESP32-C3 SuperMini with arduino-cli.
#
#   tools/build_esp32c3.sh [extra arduino-cli compile args...]
#   tools/build_esp32c3.sh -u -p /dev/ttyACM0     # build and upload
#
# Environment:
#   ARDUINO_CLI         arduino-cli binary (default: arduino-cli on PATH)
#   ARDUINO_CLI_CONFIG  optional arduino-cli config file
#   SDMHZ               optional SD SPI clock in MHz (default 20, see board file)
#
# SDFAT_FILE_TYPE=1 is passed to every compilation unit, SdFat library
# included, so SdFatConfig.h does not need to be edited.
set -eu

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_DIR=$(cd "$SCRIPT_DIR/.." && pwd)
SKETCH="$REPO_DIR/RunCPM"
FQBN="esp32:esp32:nologo_esp32c3_super_mini:CDCOnBoot=cdc,PartitionScheme=huge_app" # 3 MB app, no OTA (README "Partizioni")
CLI=${ARDUINO_CLI:-arduino-cli}

# WiFi name and password: config.ini in the SD root; wifi_secrets.h (yours,
# optional, in the sketch folder) is the reserve (see RunCPM/network_config.h).
if [ ! -f "$SKETCH/wifi_secrets.h" ]; then
    echo "note: no $SKETCH/wifi_secrets.h: the WiFi comes only from config.ini on the SD" >&2
fi

FLAGS="-DSDFAT_FILE_TYPE=1"
if [ -n "${SDMHZ:-}" ]; then
    FLAGS="$FLAGS -DSDMHZ=$SDMHZ"
fi

set -- --fqbn "$FQBN" \
    --build-property "compiler.cpp.extra_flags=$FLAGS" \
    --build-property "compiler.c.extra_flags=$FLAGS" \
    --build-path "$REPO_DIR/build/esp32c3" \
    "$@" "$SKETCH"

if [ -n "${ARDUINO_CLI_CONFIG:-}" ]; then
    exec "$CLI" --config-file "$ARDUINO_CLI_CONFIG" compile "$@"
else
    exec "$CLI" compile "$@"
fi
