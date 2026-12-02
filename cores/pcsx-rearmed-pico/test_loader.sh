#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${1:?usage: test_loader.sh OUTPUT_DIRECTORY}
mkdir -p "$out"
out=$(cd "$out" && pwd)
cd "$root"
"${CC:-gcc}" -std=gnu99 -O2 -Wall -Wextra -Werror -DFAT_WR_LINUX_TEST -pthread \
  cores/pcsx-rearmed-pico/exe_test.c emu/ps1/ps1_exe.c \
  emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c -o "$out/exe-test"
for bits in 16 32; do
  python3 cores/geolith-pico/frontend_fixture.py "$out/fat$bits.img" "$bits"
  timeout 30 "$out/exe-test" "$out/fat$bits.img"
done
