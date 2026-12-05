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
  python3 cores/pcsx-rearmed-pico/blob_identity.py "$out" "$@"
  for unit in blob_entry blob_runtime blob_hash blob_media; do
    "$compiler" "${arch[@]}" -std=gnu11 -O2 -g -Wall -Wextra -Werror -DDRC_DISABLE -I"$out" \
      -isystem "$src" -isystem "$src/include" -isystem "$src/libpcsxcore" \
      -c "cores/pcsx-rearmed-pico/$unit.c" -o "$out/host_$unit.o"
  done
  "$compiler" "${arch[@]}" -std=gnu11 -O2 -g -Wall -Wextra -Werror -c emu/ps1/ps1_state_file.c -o "$out/host_state_file.o"
  "$compiler" "${arch[@]}" -std=gnu11 -O2 -g -Wall -Wextra -Werror -DPS1_BLOB_LINKED -pthread \
    cores/pcsx-rearmed-pico/blob_test.c "$@" "$out/host_blob_entry.o" "$out/host_blob_runtime.o" "$out/host_blob_hash.o" "$out/host_blob_media.o" "$out/host_state_file.o" \
    "$out/fat_ro.o" "$out/fat_exfat.o" "$out/fat_wr.o" -o "$out/ps1-blob-host-test"
  runner=("${run_prefix[@]}" "$out/ps1-blob-host-test")
elif [[ "$mode" == flat ]]; then
  compiler=arm-linux-gnueabi-gcc; arch=(-marm -march=armv7-a -mfloat-abi=soft -static); run_prefix=(qemu-arm)
  arm-linux-gnueabi-gcc -marm -march=armv7-a -mfloat-abi=soft -static -O2 -Wall -Wextra -Werror -fno-builtin \
    -DCORE_FILE_USER_TEST -DFAT_WR_LINUX_TEST -DKONKR_KPA -pthread \
    -Icores/pcsx-rearmed-pico/test_headers -Iplatform/mt6785/include cores/pcsx-rearmed-pico/blob_test.c \
    emu/ps1/ps1_session.c emu/ps1/ps1_kpa_owner.c emu/gba/emu_ownership.c \
    emu/ps1/ps1_video.c emu/ps1/ps1_lk_host.c emu/ps1/ps1_worker.c cores/pcsx-rearmed-pico/worker_posix.c \
    emu/ps1/ps1_state_file.c cores/pcsx-rearmed-pico/blob_hash.c \
    emu/ps1/ps1_core_loader.c emu/gba/core_file.c emu/gba/fat_ro.c emu/gba/fat_exfat.c emu/gba/fat_wr.c \
    -o "$out/ps1-flat-test"
  if arm-linux-gnueabi-nm --defined-only "$out/ps1-flat-test" | grep -Eq ' (psxInt|psxRegs|pcsx_pico_memory_open)$'; then
    echo 'Production PS1 engine leaked into Linux overlay host' >&2; exit 1
  fi
  runner=(qemu-arm "$out/ps1-flat-test")
  # Package the exact executed native image, then feed the actual emitted
  # basename into the FAT image. A packager/loader path mismatch must fail here.
  printf 'synthetic menu pack for native loader packaging' > "$out/native-menu.pack"
  python3 tools/ayaneo/gba/build_sdcard.py "$out/native-menu.pack" "$out/native-sdcard" \
    --core "pcsx-rearmed-pico=$out/pcsx-flat-NOT-FOR-FLASHING.blob"
  delivered=("$out/native-sdcard/cores/"*.blob)
  test "${#delivered[@]}" -eq 1
  cmp "$out/pcsx-flat-NOT-FOR-FLASHING.blob" "${delivered[0]}"
else exit 2; fi
bash cores/pcsx-rearmed-pico/test_session.sh "$out" "$mode"
bash cores/pcsx-rearmed-pico/test_worker.sh "$out" "$mode"
"$compiler" "${arch[@]}" -O2 -Wall -Wextra -Werror cores/pcsx-rearmed-pico/blob_hash.c \
  cores/pcsx-rearmed-pico/blob_hash_test.c -o "$out/ps1-hash-test"
"${run_prefix[@]}" "$out/ps1-hash-test"
bash cores/pcsx-rearmed-pico/test_media_identity.sh
bash cores/pcsx-rearmed-pico/test_state_file.sh
for bits in 16 32; do
  python3 cores/geolith-pico/frontend_fixture.py "$out/blob-fat$bits.img" "$bits"
  args=("$out/blob-fat$bits.img")
  if [[ "$mode" == flat ]]; then args+=("${delivered[0]}"); fi
  timeout 60 "${runner[@]}" "${args[@]}"
  # A separate new crypto/state replay gate; retain the existing 60s cases.
  python3 cores/geolith-pico/frontend_fixture.py "$out/blob-fat$bits.img" "$bits"
  timeout 120 "${runner[@]}" "${args[@]}" snapshot
  # Independent reset/reopen fault gate; keep all existing limits unchanged.
  python3 cores/geolith-pico/frontend_fixture.py "$out/blob-fat$bits.img" "$bits"
  timeout 90 "${runner[@]}" "${args[@]}" reset
  # Independent external-file preflight/reopened-media replay; preserve every
  # existing timeout/gate and use a fresh original synthetic disk.
  python3 cores/geolith-pico/frontend_fixture.py "$out/blob-fat$bits.img" "$bits"
  timeout 120 "${runner[@]}" "${args[@]}" import
  if [[ "$mode" == flat ]]; then
    # Actual KPA owner/session/common admission, real FAT loader and native
    # image. Only the scheduler and already mapped physical arena are hosted.
    python3 cores/geolith-pico/frontend_fixture.py "$out/blob-fat$bits.img" "$bits"
    timeout 90 "${runner[@]}" "${args[@]}" owner
    # Same exact native image through the real reusable worker and LK output
    # bridge on a guarded 256 KiB stack. Preserve the owner gate above.
    python3 cores/geolith-pico/frontend_fixture.py "$out/blob-fat$bits.img" "$bits"
    timeout 90 "${runner[@]}" "${args[@]}" worker
  fi
done
