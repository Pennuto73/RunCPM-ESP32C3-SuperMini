#!/bin/sh
# Builds WTERM.COM with z88dk (zcc in the PATH, or the Docker image
# z88dk/z88dk) and puts it in tools/sd/A0/, where tools/prepare_sd.sh takes it.
set -eu
cd "$(dirname "$0")"
if command -v zcc >/dev/null 2>&1; then ZCC=zcc; else ZCC="docker run --rm -v $PWD:/src -w /src z88dk/z88dk zcc"; fi
$ZCC +cpm -compiler=sdcc -SO3 --max-allocs-per-node200000 wterm.c -o WTERM.COM
rm -f WTERM_*.bin wterm.reloc 2>/dev/null || true
mv WTERM.COM ../../tools/sd/A0/WTERM.COM
ls -l ../../tools/sd/A0/WTERM.COM
