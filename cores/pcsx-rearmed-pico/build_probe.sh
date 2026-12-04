#!/usr/bin/env bash
# CPU/memory/GTE/MMIO/timing/DMA/SPU/GPU/BIOS HLE/SIO/MDEC/CD, not a loadable image.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
src=${1:?usage: build_probe.sh UPSTREAM OUTPUT_DIRECTORY host|arm-linux|native}
out=${2:?missing output directory}
mode=${3:?missing mode}
src=$(cd "$src" && pwd)
mkdir -p "$out"
out=$(cd "$out" && pwd)
cd "$root"
python3 cores/pcsx-rearmed-pico/verify_source.py "$src"
python3 cores/pcsx-rearmed-pico/sector_vectors.py "$out/cooked_vectors.h"
arch=()
case "$mode" in
  host) prefix=; compiler=${CC:-gcc} ;;
  arm-linux) prefix=${ARM_LINUX_PREFIX:-arm-linux-gnueabi-}; compiler=${prefix}gcc
    arch=(-marm -march=armv7-a -mfloat-abi=soft) ;;
  native) prefix=${CROSS_COMPILE:-arm-none-eabi-}; compiler=${prefix}gcc
    arch=(-marm -march=armv7-a -mfloat-abi=soft) ;;
  *) echo "Unknown mode: $mode" >&2; exit 2 ;;
esac
common=(-std=gnu99 -O2 -g -Wall -ffreestanding -fno-builtin
  -ffunction-sections -fdata-sections -DDRC_DISABLE -DP_HAVE_MMAP=0
  -DP_HAVE_POSIX_MEMALIGN=0 -I"$src/include" -I"$src/libpcsxcore"
  -I"$root/include/lib")
objects=()
spu_objects=()
gpu_objects=()
font_objects=()
io_objects=()
python3 cores/pcsx-rearmed-pico/prepare_r3000a.py "$src/libpcsxcore/r3000a.c" "$out/r3000a_native.c"
"$compiler" "${arch[@]}" "${common[@]}" -I"$root/cores/pcsx-rearmed-pico" \
  -c "$out/r3000a_native.c" -o "$out/r3000a.o"
objects+=("$out/r3000a.o")
for unit in gte gte_nf gte_divider psxhw psxevents psxdma spu gpu; do
  "$compiler" "${arch[@]}" "${common[@]}" -c "$src/libpcsxcore/$unit.c" -o "$out/$unit.o"
  objects+=("$out/$unit.o")
done
python3 cores/pcsx-rearmed-pico/prepare_counters.py "$src/libpcsxcore/psxcounters.c" "$out/psxcounters_native.c"
"$compiler" "${arch[@]}" "${common[@]}" -I"$root/cores/pcsx-rearmed-pico" \
  -c "$out/psxcounters_native.c" -o "$out/psxcounters.o"
objects+=("$out/psxcounters.o")
python3 cores/pcsx-rearmed-pico/prepare_interpreter.py "$src/libpcsxcore/psxinterpreter.c" "$out/psxinterpreter_native.c"
"$compiler" "${arch[@]}" "${common[@]}" -I"$src" -I"$root/cores/pcsx-rearmed-pico" \
  -c "$out/psxinterpreter_native.c" -o "$out/psxinterpreter.o"
objects+=("$out/psxinterpreter.o")
python3 cores/pcsx-rearmed-pico/prepare_memory.py "$src/libpcsxcore/psxmem.c" "$out/psxmem_native.c"
"$compiler" "${arch[@]}" "${common[@]}" -c "$out/psxmem_native.c" -o "$out/psxmem.o"
objects+=("$out/psxmem.o")
python3 cores/pcsx-rearmed-pico/prepare_pad.py "$src/libpcsxcore/pad.c" "$out/pad_native.c"
"$compiler" "${arch[@]}" "${common[@]}" -c "$out/pad_native.c" -o "$out/pad.o"
python3 cores/pcsx-rearmed-pico/prepare_sio.py "$src/libpcsxcore/sio.c" "$out/sio_native.c"
"$compiler" "${arch[@]}" "${common[@]}" -c "$out/sio_native.c" -o "$out/sio.o"
objects+=("$out/pad.o" "$out/sio.o"); io_objects+=("$out/pad.o" "$out/sio.o")
python3 cores/pcsx-rearmed-pico/prepare_mdec.py "$src/libpcsxcore/mdec.c" "$out/mdec_native.c"
"$compiler" "${arch[@]}" "${common[@]}" -c "$out/mdec_native.c" -o "$out/mdec.o"
objects+=("$out/mdec.o")
python3 cores/pcsx-rearmed-pico/prepare_cdrom.py "$src/libpcsxcore/cdrom.c" "$out/cdrom_native.c"
"$compiler" "${arch[@]}" "${common[@]}" -c "$out/cdrom_native.c" -o "$out/cdrom.o"
"$compiler" "${arch[@]}" "${common[@]}" -c "$src/libpcsxcore/decode_xa.c" -o "$out/decode_xa.o"
objects+=("$out/cdrom.o" "$out/decode_xa.o")
# Actual BIOS services and generated RAM/ROM trampolines, with bounded font
# inflation through our bridge. No commercial BIOS image or OS ZIP provider.
python3 cores/pcsx-rearmed-pico/prepare_bios.py "$src/libpcsxcore/psxbios.c" "$out/psxbios_native.c"
"$compiler" "${arch[@]}" "${common[@]}" -Duncompress=pcsx_pico_hle_uncompress \
  -include "$root/cores/pcsx-rearmed-pico/pcsx_cd.h" \
  -c "$out/psxbios_native.c" -o "$out/psxbios.o"
objects+=("$out/psxbios.o")
# Isolate LK zlib headers from LK's unrelated libc headers on host/ARM Linux.
mkdir -p "$out/zheaders/lib"
for header in zlib zconf zutil crc inffast inffixed inflate inftrees; do
  cp "$root/include/lib/$header.h" "$out/zheaders/lib/"
done
for unit in adler32 inffast inflate inftrees zutil; do
  "$compiler" "${arch[@]}" -std=gnu99 -O2 -g -Wall -ffreestanding -fno-builtin \
    -ffunction-sections -fdata-sections -DMY_ZCALLOC -I"$out/zheaders" \
    -c "$root/lib/zlib/$unit.c" -o "$out/z_$unit.o"
  objects+=("$out/z_$unit.o"); font_objects+=("$out/z_$unit.o")
done
# This includes the unchanged LK CRC algorithm through an explicit zlib API
# type bridge; bare-metal newlib's uint32_t differs from zlib's unsigned int.
"$compiler" "${arch[@]}" -std=gnu99 -O2 -g -Wall -ffreestanding -fno-builtin \
  -ffunction-sections -fdata-sections -I"$out/zheaders" \
  -c "$root/cores/pcsx-rearmed-pico/pcsx_crc32.c" -o "$out/z_crc32.o"
objects+=("$out/z_crc32.o"); font_objects+=("$out/z_crc32.o")
for unit in gpu vout_pl prim; do
  "$compiler" "${arch[@]}" "${common[@]}" -DGPULIB_USE_MMAP=1 -DGPU_PEOPS \
    -include "$root/cores/pcsx-rearmed-pico/gpu_backend_names.h" \
    -c "$src/plugins/gpulib/$unit.c" -o "$out/gpulib_$unit.o"
  objects+=("$out/gpulib_$unit.o"); gpu_objects+=("$out/gpulib_$unit.o")
done
# Upstream requires this aliasing rule for its P.E.Op.S. rasterizer.
"$compiler" "${arch[@]}" "${common[@]}" -fno-strict-aliasing -DGPU_PEOPS \
  -include "$root/cores/pcsx-rearmed-pico/gpu_backend_names.h" \
  -c "$src/plugins/dfxvideo/gpulib_if.c" -o "$out/peops.o"
objects+=("$out/peops.o"); gpu_objects+=("$out/peops.o")
python3 cores/pcsx-rearmed-pico/prepare_spu_state.py "$src/plugins/dfsound/freeze.c" "$out/spu_freeze_native.c"
for unit in spu dma registers freeze; do
  source_path="$src/plugins/dfsound/$unit.c"
  if [[ "$unit" == spu ]]; then source_path="$out/spu_native.c"; fi
  if [[ "$unit" == freeze ]]; then source_path="$out/spu_freeze_native.c"; fi
  "$compiler" "${arch[@]}" -I"$src/plugins/dfsound" "${common[@]}" \
    -include "$root/cores/pcsx-rearmed-pico/spu_backend_names.h" \
    -c "$source_path" -o "$out/dfsound_$unit.o"
  objects+=("$out/dfsound_$unit.o")
  spu_objects+=("$out/dfsound_$unit.o")
done
if [[ "$mode" != host ]]; then
  for unit in gte_arm gte_nf_arm; do
    "$compiler" "${arch[@]}" -I"$src/include" -c "$src/libpcsxcore/$unit.S" -o "$out/$unit.o"
    objects+=("$out/$unit.o")
  done
  "$compiler" "${arch[@]}" -I"$src/include" -c "$src/plugins/dfsound/arm_utils.S" -o "$out/dfsound_arm_utils.o"
  objects+=("$out/dfsound_arm_utils.o")
  spu_objects+=("$out/dfsound_arm_utils.o")
fi
# System-header treatment is limited to the unmodified upstream headers. Our
# adapter, loader, harness and the real FAT implementation keep strict warnings.
own=(-std=gnu99 -O2 -g -Wall -Wextra -Werror -ffunction-sections -fdata-sections
  -DDRC_DISABLE -I"$out" -isystem "$src" -isystem "$src/include" -isystem "$src/libpcsxcore")
for path in cores/pcsx-rearmed-pico/pcsx_exe.c cores/pcsx-rearmed-pico/pcsx_memory.c cores/pcsx-rearmed-pico/pcsx_runtime.c cores/pcsx-rearmed-pico/pcsx_state.c cores/pcsx-rearmed-pico/pcsx_snapshot.c cores/pcsx-rearmed-pico/pcsx_cpu.c cores/pcsx-rearmed-pico/pcsx_cache.c cores/pcsx-rearmed-pico/pcsx_timing.c \
  cores/pcsx-rearmed-pico/pcsx_spu.c cores/pcsx-rearmed-pico/pcsx_gpu.c \
  cores/pcsx-rearmed-pico/pcsx_bios.c cores/pcsx-rearmed-pico/pcsx_io.c \
  cores/pcsx-rearmed-pico/pcsx_mdec.c cores/pcsx-rearmed-pico/pcsx_machine.c \
  cores/pcsx-rearmed-pico/pcsx_cd.c emu/ps1/ps1_disc.c emu/ps1/ps1_iso.c emu/ps1/ps1_media.c \
  emu/ps1/ps1_exe.c emu/ps1/ps1_cards.c; do
  unit=$(basename "$path" .c)
  "$compiler" "${arch[@]}" "${own[@]}" -ffreestanding -fno-builtin -c "$path" -o "$out/$unit.o"
  objects+=("$out/$unit.o")
done
font_objects+=("$out/pcsx_bios.o")
io_objects+=("$out/pcsx_io.o" "$out/ps1_cards.o")
production_objects=("${objects[@]}")
if [[ "$mode" == native ]]; then
  "${prefix}ld" -r "${objects[@]}" -o "$out/pcsx-cpu-NOT-FOR-FLASHING.o"
  "${prefix}nm" -u "$out/pcsx-cpu-NOT-FOR-FLASHING.o" > "$out/imports.txt"
  "${prefix}nm" -u "${spu_objects[@]}" > "$out/spu-imports.txt"
  "${prefix}nm" -u "$out/pcsx_spu.o" > "$out/spu-state-imports.txt"
  "${prefix}nm" -u "$out/pcsx_bios.o" > "$out/bios-state-imports.txt"
  "${prefix}nm" -u "${gpu_objects[@]}" > "$out/gpu-imports.txt"
  "${prefix}nm" -u "$out/pcsx_gpu.o" > "$out/gpu-state-imports.txt"
  "${prefix}nm" -u "${font_objects[@]}" > "$out/font-imports.txt"
  "${prefix}nm" -u "$out/psxbios.o" > "$out/bios-imports.txt"
  "${prefix}nm" -u "$out/psxmem.o" "$out/pcsx_memory.o" > "$out/memory-imports.txt"
  "${prefix}nm" -u "$out/pcsx_runtime.o" > "$out/runtime-imports.txt"
  "${prefix}nm" -u "$out/pcsx_machine.o" > "$out/machine-imports.txt"
  "${prefix}nm" -u "$out/r3000a.o" > "$out/r3000a-imports.txt"
  "${prefix}nm" -u "$out/pcsx_state.o" > "$out/state-imports.txt"
  "${prefix}nm" -u "$out/pcsx_snapshot.o" > "$out/snapshot-imports.txt"
  "${prefix}nm" -u "$out/pcsx_cache.o" > "$out/cache-imports.txt"
  "${prefix}nm" -u "$out/pcsx_cpu.o" > "$out/cpu-state-imports.txt"
  "${prefix}nm" -u "${io_objects[@]}" > "$out/io-imports.txt"
  "${prefix}nm" -u "$out/pcsx_io.o" > "$out/io-state-imports.txt"
  "${prefix}nm" -u "$out/pcsx_cd.o" > "$out/cd-state-imports.txt"
  "${prefix}nm" -u "$out/pcsx_timing.o" > "$out/timer-state-imports.txt"
  "${prefix}nm" -u "$out/mdec.o" > "$out/mdec-imports.txt"
  "${prefix}nm" -u "$out/pcsx_mdec.o" > "$out/mdec-state-imports.txt"
  "${prefix}nm" -u "$out/cdrom.o" "$out/pcsx_cd.o" "$out/ps1_disc.o" "$out/ps1_iso.o" "$out/ps1_media.o" "$out/decode_xa.o" > "$out/cd-imports.txt"
  "${prefix}nm" --defined-only "$out/pcsx-cpu-NOT-FOR-FLASHING.o" > "$out/exports.txt"
  "${prefix}readelf" -h -A "$out/pcsx-cpu-NOT-FOR-FLASHING.o" > "$out/elf.txt"
  python3 cores/pcsx-rearmed-pico/check_inventory.py "$out"
  cp cores/pcsx-rearmed-pico/upstream.json "$src/COPYING" "$out/"
  cp "$src/libpcsxcore/sjisfont.h" "$out/Shinonome-font-source-and-notice.h"
  cp "$root/include/lib/zlib.h" "$out/zlib-license-and-api.h"
  python3 cores/pcsx-rearmed-pico/build_blob.py "$out" "$src" "${production_objects[@]}"
  echo 'PCSX ARM freestanding CPU/MMIO/timer/IRQ/DMA/SPU/GPU/BIOS-HLE/SIO/MDEC/CD inventory passed'
  exit 0
fi
for path in cores/pcsx-rearmed-pico/probe_services.c cores/pcsx-rearmed-pico/exe_test.c \
  cores/pcsx-rearmed-pico/memory_test.c \
  cores/pcsx-rearmed-pico/runtime_test.c \
  cores/pcsx-rearmed-pico/state_test.c \
  cores/pcsx-rearmed-pico/cache_test.c \
  cores/pcsx-rearmed-pico/cpu_test.c \
  cores/pcsx-rearmed-pico/cpu_restore_test.c \
  cores/pcsx-rearmed-pico/timing_test.c \
  cores/pcsx-rearmed-pico/spu_test.c \
  cores/pcsx-rearmed-pico/gpu_test.c \
  cores/pcsx-rearmed-pico/bios_test.c \
  cores/pcsx-rearmed-pico/io_test.c \
  cores/pcsx-rearmed-pico/mdec_test.c \
  cores/pcsx-rearmed-pico/cd_test.c \
  cores/pcsx-rearmed-pico/iso_test.c \
  emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c; do
  unit=$(basename "$path" .c)
  "$compiler" "${arch[@]}" "${own[@]}" -DFAT_WR_LINUX_TEST -DPCSX_INTERPRETER_TEST -pthread \
    -c "$path" -o "$out/$unit.o"
  objects+=("$out/$unit.o")
done
link=()
runner=()
if [[ "$mode" == arm-linux ]]; then
  link=(-static)
  runner=(qemu-arm)
fi
"$compiler" "${arch[@]}" "${link[@]}" -pthread -Wl,--gc-sections -Wl,--wrap=pcsx_pico_gpu_snapshot_restore \
  "${objects[@]}" -o "$out/pcsx-exe-probe"
for bits in 16 32; do
  python3 cores/geolith-pico/frontend_fixture.py "$out/fat$bits.img" "$bits"
  timeout 30 "${runner[@]}" "$out/pcsx-exe-probe" "$out/fat$bits.img"
done
bash cores/pcsx-rearmed-pico/test_blob.sh "$out" "$mode" "$src" "${production_objects[@]}"
