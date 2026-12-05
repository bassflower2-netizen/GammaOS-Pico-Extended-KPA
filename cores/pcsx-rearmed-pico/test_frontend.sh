#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/include/lib" "$work/include/platform"
printf '#include <zlib.h>\n' > "$work/include/lib/zlib.h"
printf 'int ayaneo_volume_dir(void);\n' > "$work/include/platform/ayaneo_volume_input.h"
flags=(-std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined)
"${CC:-cc}" "${flags[@]}" -I"$work/include" -Icores/pcsx-rearmed-pico/test_headers \
  cores/pcsx-rearmed-pico/frontend_lifecycle_test.c -o "$work/lifecycle"
timeout 30 "$work/lifecycle"
"${CC:-cc}" "${flags[@]}" -ffunction-sections -fdata-sections \
  cores/pcsx-rearmed-pico/resume_profile_test.c cores/pcsx-rearmed-pico/blob_hash.c \
  emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c \
  -Wl,--gc-sections -o "$work/resume-profile"
for bits in 16 32; do
  python3 cores/geolith-pico/frontend_fixture.py "$work/profile.img" "$bits"
  timeout 30 "$work/resume-profile" "$work/profile.img"
done
for board in kpa other; do
  defs=();if [ "$board" = kpa ]; then defs+=(-DKONKR_KPA);fi
  "${CC:-cc}" "${flags[@]}" -Wno-unused-parameter -Wno-unused-function \
    -ffunction-sections -fdata-sections "${defs[@]}" -I"$work/include" \
    cores/pcsx-rearmed-pico/frontend_scan_test.c emu/ps1/ps1_cart_path.c \
    emu/gba/sd_fat.c emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c emu/gba/pico_fold.c \
    -Wl,--gc-sections -lz -o "$work/scan-$board"
  for bits in 16 32; do
    python3 cores/geolith-pico/frontend_fixture.py "$work/card.img" "$bits"
    timeout 30 "$work/scan-$board" "$work/card.img"
  done
done
"${CC:-cc}" "${flags[@]}" -ffunction-sections -fdata-sections \
  cores/pcsx-rearmed-pico/package_loader_test.c emu/ps1/ps1_core_loader.c \
  emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c \
  -Wl,--gc-sections -o "$work/package-loader"
python3 cores/pcsx-rearmed-pico/frontend_package_test.py "$work/package-loader"
