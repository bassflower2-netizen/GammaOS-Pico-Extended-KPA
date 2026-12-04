#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
out=${1:?output directory}; mode=${2:?host or arm-linux or flat}
compiler=${CC:-gcc}; arch=(); runner=()
case "$mode" in
  host) ;;
  arm-linux|flat) compiler=arm-linux-gnueabi-gcc; arch=(-marm -march=armv7-a -mfloat-abi=soft -static); runner=(qemu-arm) ;;
  *) exit 2 ;;
esac
mkdir -p "$out"
"$compiler" "${arch[@]}" -std=gnu99 -O2 -Wall -Wextra -Werror -DKONKR_KPA \
  -ffunction-sections -fdata-sections -Icores/pcsx-rearmed-pico/test_headers -Iplatform/mt6785/include \
  cores/pcsx-rearmed-pico/session_test.c emu/ps1/ps1_session.c emu/ps1/ps1_kpa_owner.c \
  emu/ps1/ps1_state_file.c cores/pcsx-rearmed-pico/blob_hash.c \
  emu/gba/emu_ownership.c emu/gba/fat_ro.c emu/gba/fat_exfat.c \
  -Wl,--gc-sections -o "$out/ps1-session-test"
timeout 30 "${runner[@]}" "$out/ps1-session-test"
