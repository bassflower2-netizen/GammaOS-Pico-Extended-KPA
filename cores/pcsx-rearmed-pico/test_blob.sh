#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=$(cd "${1:?output directory}" && pwd)
mode=${2:?host or flat}
shift 2
cd "$root"
if [[ "$mode" == host || "$mode" == arm-linux ]]; then
  src=${1:?upstream directory}; shift
  compiler=gcc; arch=(); run_prefix=()
  if [[ "$mode" == arm-linux ]]; then compiler=arm-linux-gnueabi-gcc; arch=(-marm -march=armv7-a -mfloat-abi=soft -static); run_prefix=(qemu-arm); fi
  for unit in blob_entry blob_runtime; do
    "$compiler" "${arch[@]}" -std=gnu11 -O2 -g -Wall -Wextra -Werror -DDRC_DISABLE -I"$out" \
      -isystem "$src" -isystem "$src/include" -isystem "$src/libpcsxcore" \
      -c "cores/pcsx-rearmed-pico/$unit.c" -o "$out/host_$unit.o"
  done
  "$compiler" "${arch[@]}" -std=gnu11 -O2 -g -Wall -Wextra -Werror -DPS1_BLOB_LINKED -pthread \
    cores/pcsx-rearmed-pico/blob_test.c "$@" "$out/host_blob_entry.o" "$out/host_blob_runtime.o" \
    "$out/fat_ro.o" "$out/fat_exfat.o" "$out/fat_wr.o" -o "$out/ps1-blob-host-test"
  runner=("${run_prefix[@]}" "$out/ps1-blob-host-test")
elif [[ "$mode" == flat ]]; then
  arm-linux-gnueabi-gcc -marm -march=armv7-a -mfloat-abi=soft -static -O2 -Wall -Wextra -Werror -fno-builtin \
    -DCORE_FILE_USER_TEST -DFAT_WR_LINUX_TEST -pthread cores/pcsx-rearmed-pico/blob_test.c \
    emu/ps1/ps1_core_loader.c emu/gba/core_file.c emu/gba/fat_ro.c emu/gba/fat_exfat.c emu/gba/fat_wr.c \
    -o "$out/ps1-flat-test"
  if arm-linux-gnueabi-nm --defined-only "$out/ps1-flat-test" | grep -Eq ' (psxInt|psxRegs|pcsx_pico_memory_open)$'; then
    echo 'Production PS1 engine leaked into Linux overlay host' >&2; exit 1
  fi
  runner=(qemu-arm "$out/ps1-flat-test")
else exit 2; fi
for bits in 16 32; do
  python3 cores/geolith-pico/frontend_fixture.py "$out/blob-fat$bits.img" "$bits"
  args=("$out/blob-fat$bits.img")
  if [[ "$mode" == flat ]]; then args+=("$out/pcsx-flat-NOT-FOR-FLASHING.blob"); fi
  timeout 60 "${runner[@]}" "${args[@]}"
done
