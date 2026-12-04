#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${1:?usage: test_loader.sh OUTPUT_DIRECTORY}
mkdir -p "$out"
out=$(cd "$out" && pwd)
cd "$root"
# Check the production type contract before the host libc can supply extra
# macros. LK's private stdint.h defines the integer types, but no UINT32_MAX.
mkdir -p "$out/lk-headers"
cp include/stdint.h "$out/lk-headers/"
"${CC:-gcc}" -std=gnu99 -Wall -Wextra -Werror -ffreestanding \
  -I"$out/lk-headers" -fsyntax-only emu/ps1/ps1_exe.c emu/ps1/ps1_cards.c emu/ps1/ps1_disc.c emu/ps1/ps1_iso.c emu/ps1/ps1_media.c emu/ps1/ps1_session.c
"${CC:-gcc}" -std=gnu99 -Wall -Wextra -Werror -ffreestanding -DKONKR_KPA \
  -I"$out/lk-headers" -Iplatform/mt6785/include -fsyntax-only emu/ps1/ps1_kpa_owner.c
"${CC:-gcc}" -std=gnu99 -O2 -Wall -Wextra -Werror -DFAT_WR_LINUX_TEST -pthread \
  cores/pcsx-rearmed-pico/exe_test.c emu/ps1/ps1_exe.c \
  emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c -o "$out/exe-test"
for bits in 16 32; do
  python3 cores/geolith-pico/frontend_fixture.py "$out/fat$bits.img" "$bits"
  timeout 30 "$out/exe-test" "$out/fat$bits.img"
done
