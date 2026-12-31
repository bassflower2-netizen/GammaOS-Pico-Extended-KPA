#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Closed freestanding core under the native ELF loader; not a flat KPA image.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root"
source_dir=$(realpath "${1:?upstream source}")
out=$(realpath -m "${2:?output directory}")
mode=${3:?host or arm-linux}
compiler=${CC:-cc};nmtool=nm;runner=();testlibs=();stackflags=()
case "$mode" in
  host) stackflags=(-mstack-protector-guard=global) ;;
  arm-linux)
    compiler=arm-linux-gnueabi-gcc;nmtool=arm-linux-gnueabi-nm
    runner=(qemu-arm -L /usr/arm-linux-gnueabi)
    testlibs=(-Wl,--push-state,--no-as-needed -latomic -Wl,--pop-state)
    ;;
  *) exit 2 ;;
esac
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 cores/yabause-pico/generate_scsp_tables.py --check
python3 cores/yabause-pico/prepare_source.py "$source_dir" "$work/source"
includes=(-DHAVE_STDINT_H=1 -D__LIBRETRO__ -I"$work/source/yabause/src" -I"$work/source/yabause/src/libretro/libretro-common/include")
# Production selects no native runtime, CRT or sanitizer. It retains explicit
# strong stack protection; only the once-only seed/fatal provider is exempt.
flags=(-std=gnu99 -O3 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fPIC -fvisibility=hidden -ffunction-sections -fdata-sections -fstack-protector-strong "${stackflags[@]}")
objects=()
for source in cores/yabause-pico/arena.c cores/yabause-pico/runtime.c cores/yabause-pico/fault.c \
  cores/yabause-pico/engine.c cores/yabause-pico/state_cd.c cores/yabause-pico/state_io.c cores/yabause-pico/state_envelope.c cores/yabause-pico/state_restore.c cores/yabause-pico/lk_api.c cores/yabause-pico/scsp_tables.c \
  cores/yabause-pico/ip_token.c cores/yabause-pico/errors.c cores/yabause-pico/diagnostic.c \
  cores/yabause-pico/noise.c cores/yabause-pico/backup.c cores/yabause-pico/pad.c \
  cores/yabause-pico/ticks.c cores/yabause-pico/rtc.c cores/yabause-pico/bios.c \
  cores/yabause-pico/fat_cd.c emu/gba/fat_ro.c emu/gba/fat_exfat.c \
  emu/ps1/ps1_disc.c emu/ps1/ps1_media.c emu/ps1/ps1_iso.c emu/ps1/ps1_exe.c; do
  object="$out/$(basename "${source%.c}").o"
  extra=();if [[ "$source" == */fault.c ]];then extra=(-fno-stack-protector);fi
  "$compiler" "${flags[@]}" "${extra[@]}" -Wall -Wextra -Werror "${includes[@]}" -c "$source" -o "$object"
  objects+=("$object")
done
# Resolve compiler arithmetic from its explicit static provider. No libc,
# libm, libgcc_s, OS service, startup object or native loader service is linked.
libgcc=$("$compiler" -print-libgcc-file-name)
test -f "$libgcc"
shared="-nostdlib -shared -Wl,--no-undefined,-Bsymbolic,--gc-sections,-soname,saturn-production-NOT-FOR-FLASHING.so,--version-script=$root/cores/yabause-pico/production_exports.map,-Map=$out/production.map"
for name in malloc calloc realloc free memalign aligned_alloc posix_memalign strdup strndup memcpy memmove memset memcmp strlen strcmp strcpy strncpy strcat abs __memcpy_chk __strcpy_chk __memset_chk __memmove_chk __strcat_chk __strncpy_chk __strncat_chk __stack_chk_fail raise;do
  shared+=",--wrap=$name"
done
CFLAGS="${flags[*]}" CXXFLAGS="${flags[*]}" \
make -C "$work/source/yabause/src/libretro" -j"${SATURN_JOBS:-2}" \
  platform=unix CC="$compiler" CXX="$compiler" CC_AS="$compiler" \
  HAVE_SSE=0 HAVE_THREADS=0 HAVE_MUSASHI=1 ENABLE_CHD=0 ENABLE_ZLIB=0 \
  FASTMATH=0 DYNAREC=0 USE_PLAY_JIT=0 DEBUG=0 \
  TARGET="$out/saturn-production-NOT-FOR-FLASHING.so" SHARED="$shared" LIBS="${objects[*]} $libgcc"
"$nmtool" -D --undefined-only "$out/saturn-production-NOT-FOR-FLASHING.so" > "$out/production-imports.txt"
"$nmtool" -D --defined-only "$out/saturn-production-NOT-FOR-FLASHING.so" > "$out/production-exports.txt"
"$nmtool" --undefined-only "$out/engine.o" > "$out/production-stack-imports.txt"
readelf -W -d -h -l -r "$out/saturn-production-NOT-FOR-FLASHING.so" > "$out/production-elf.txt"
python3 - "$out" "$mode" <<'PY'
from pathlib import Path
import sys
import re
out=Path(sys.argv[1])
imports=out.joinpath('production-imports.txt').read_text().strip()
assert not imports, f'production module still imports native services: {imports}'
exports={line.split()[-1] for line in out.joinpath('production-exports.txt').read_text().splitlines() if line.split()}
assert exports=={'saturn_lk_get_api'}, f'production exports leaked: {exports}'
elf=out.joinpath('production-elf.txt').read_text()
assert all(tag not in elf for tag in ['(NEEDED)','(INIT)','(INIT_ARRAY)','(FINI)','(FINI_ARRAY)','(TEXTREL)','(RPATH)','(RUNPATH)']), 'native runtime/startup dependency'
assert 'DYN (Shared object file)' in elf
assert not re.search(r'^\s*(INTERP|TLS)\s',elf,re.M), 'native interpreter/TLS segment'
relocations=set(re.findall(r'\bR_[A-Z0-9_]+',elf))
assert relocations and all(r.endswith('_RELATIVE') for r in relocations), f'non-relative production fixups: {relocations}'
if sys.argv[2]=='arm-linux':assert 'ELF32' in elf and 'ARM' in elf
stack=out.joinpath('production-stack-imports.txt').read_text()
assert '__stack_chk_guard' in stack and '__stack_chk_fail' in stack, 'production engine lost stack protection'
print('Saturn closed production ELF: zero imports/DT_NEEDED/CRT hooks; only relative fixups; sole LK query export; explicit static compiler arithmetic; strong private stack protection')
PY
# Same real public-API fixture as the sanitizer-backed native module. The
# driver remains checked; no direct private engine symbol can satisfy it.
"$compiler" -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all \
  cores/yabause-pico/lk_api_test.c -L"$out" -l:saturn-production-NOT-FOR-FLASHING.so \
  '-Wl,-rpath,$ORIGIN' "${testlibs[@]}" -o "$out/saturn-production-api-test"
timeout 60 "${runner[@]}" "$out/saturn-production-api-test"
# Extract bounded flat segments/fixups, then execute without linking the module
# or invoking a native ELF loader. Keep both independent execution paths.
python3 cores/yabause-pico/pack_image_test.py "$out/saturn-production-NOT-FOR-FLASHING.so"
python3 cores/yabause-pico/pack_image.py "$out/saturn-production-NOT-FOR-FLASHING.so" "$out"
"$compiler" -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all \
  -Dmain=saturn_api_fixture -Dsaturn_lk_get_api=saturn_test_query \
  -c cores/yabause-pico/lk_api_test.c -o "$out/flat-api-fixture.o"
"$compiler" -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all \
  -I"$out" cores/yabause-pico/image.c cores/yabause-pico/image_test.c "$out/flat-api-fixture.o" \
  "${testlibs[@]}" -o "$out/saturn-flat-test"
timeout 120 "${runner[@]}" "$out/saturn-flat-test" "$out/saturn-flat-NOT-FOR-FLASHING.image"
# The FAT wrapper uses the exact same image and real core, with no module link.
"$compiler" -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all \
  -I"$out" cores/yabause-pico/image.c cores/yabause-pico/image_fat.c \
  cores/yabause-pico/image_fat_test.c emu/gba/fat_ro.c emu/gba/fat_exfat.c \
  "$out/flat-api-fixture.o" "${testlibs[@]}" -o "$out/saturn-fat-image-test"
timeout 120 "${runner[@]}" "$out/saturn-fat-image-test" "$out/saturn-flat-NOT-FOR-FLASHING.image"
# Compile the actual KPA owner, shared arbiter and LK cache helper. Only the
# platform reservation/critical-section primitives are supplied by the fixture.
# LK provides typedefs but no ISO limit/literal macros in its own stdint.h.
# Isolate that exact header so host libc headers can still serve the probe.
mkdir -p "$out/lk-limits-include"
cp include/stdint.h "$out/lk-limits-include/stdint.h"
"$compiler" -std=gnu99 -Wall -Wextra -Werror -fsyntax-only -DKONKR_KPA -DCORE_FILE_USER_TEST \
  -I"$out/lk-limits-include" -Iplatform/mt6785/include \
  cores/yabause-pico/image.c cores/yabause-pico/image_fat.c emu/saturn/saturn_kpa_owner.c emu/saturn/saturn_session.c emu/saturn/saturn_state_file.c emu/saturn/saturn_boot.c emu/gba/core_file.c
printf '%s\n' 'Saturn integrated loaders/owner/cache compile with the actual minimal LK stdint header'
mkdir -p "$out/owner-include/kernel"
cat > "$out/owner-include/kernel/thread.h" <<'THREAD'
#ifndef SATURN_OWNER_TEST_THREAD_H
#define SATURN_OWNER_TEST_THREAD_H
void enter_critical_section(void);
void exit_critical_section(void);
#endif
THREAD
"$compiler" -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all \
  -DCORE_FILE_USER_TEST -Dcore_file_sync_code=saturn_test_real_sync \
  -c emu/gba/core_file.c -o "$out/owner-cache.o"
"$compiler" -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all \
  -DKONKR_KPA -I"$out" -I"$out/owner-include" -Iplatform/mt6785/include \
  cores/yabause-pico/image.c cores/yabause-pico/image_fat.c cores/yabause-pico/kpa_owner_test.c \
  emu/saturn/saturn_kpa_owner.c emu/gba/emu_ownership.c emu/gba/fat_ro.c emu/gba/fat_exfat.c \
  "$out/owner-cache.o" "${testlibs[@]}" -o "$out/saturn-kpa-owner-test"
timeout 120 "${runner[@]}" "$out/saturn-kpa-owner-test" "$out/saturn-flat-NOT-FOR-FLASHING.image"
# Boot original generated BIOS reset vectors with optional real CS2/ISO media
# through the KPA/session gate, without a shared-object link or manual bootstrap.
"$compiler" -std=gnu99 -DFAT_WR_LINUX_TEST -pthread -O1 -g -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all \
  -DKONKR_KPA -I"$out" -I"$out/owner-include" -Iplatform/mt6785/include \
  cores/yabause-pico/image.c cores/yabause-pico/image_fat.c cores/yabause-pico/session_test.c \
  emu/saturn/saturn_kpa_owner.c emu/saturn/saturn_session.c emu/saturn/saturn_state_file.c emu/gba/emu_ownership.c \
  emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c "$out/owner-cache.o" "${testlibs[@]}" -o "$out/saturn-session-test"
timeout 120 "${runner[@]}" "$out/saturn-session-test" "$out/saturn-flat-NOT-FOR-FLASHING.image"
SATURN_TEST_SLOTS=1 timeout 180 "${runner[@]}" "$out/saturn-session-test" "$out/saturn-flat-NOT-FOR-FLASHING.image"
# Re-run the actual owned flat BIOS/CD machine through production Kick/Done
# dispatch on a guarded real 256 KiB stack, including scheduler failure paths.
"$compiler" -std=gnu99 -DFAT_WR_LINUX_TEST -O1 -g -Wall -Wextra -Werror -pthread -fsanitize=undefined -fno-sanitize-recover=all \
  -DKONKR_KPA -DSATURN_WORKER_TEST -I"$out" -Icores/yabause-pico/test_headers -Iplatform/mt6785/include \
  cores/yabause-pico/image.c cores/yabause-pico/image_fat.c cores/yabause-pico/session_test.c \
  cores/yabause-pico/worker_posix.c emu/saturn/saturn_worker.c emu/saturn/saturn_kpa_owner.c \
  emu/saturn/saturn_session.c emu/saturn/saturn_state_file.c emu/gba/emu_ownership.c emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c \
  "$out/owner-cache.o" "${testlibs[@]}" -o "$out/saturn-worker-test"
for scenario in normal stack create resume; do
  timeout 120 "${runner[@]}" "$out/saturn-worker-test" "$out/saturn-flat-NOT-FOR-FLASHING.image" "$scenario"
done
"$compiler" -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all \
  -DKONKR_KPA cores/yabause-pico/boot_test.c emu/saturn/saturn_boot.c \
  cores/yabause-pico/image.c cores/yabause-pico/image_fat.c emu/gba/fat_ro.c emu/gba/fat_exfat.c \
  "${testlibs[@]}" -o "$out/saturn-boot-test"
timeout 30 "${runner[@]}" "$out/saturn-boot-test" "$out/saturn-flat-NOT-FOR-FLASHING.image"
# Validate hardware services independently, then bind those exact services to
# the real owned flat core and persistent worker in every scheduler scenario.
"$compiler" -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all \
  -Icores/yabause-pico/test_headers cores/yabause-pico/lk_host_test.c emu/saturn/saturn_lk_host.c \
  "${testlibs[@]}" -o "$out/saturn-lk-services-test"
timeout 30 "${runner[@]}" "$out/saturn-lk-services-test"
"$compiler" -std=gnu99 -DFAT_WR_LINUX_TEST -O1 -g -Wall -Wextra -Werror -pthread -fsanitize=undefined -fno-sanitize-recover=all \
  -DKONKR_KPA -DSATURN_WORKER_TEST -DSATURN_HOST_TEST -I"$out" -Icores/yabause-pico/test_headers -Iplatform/mt6785/include \
  cores/yabause-pico/image.c cores/yabause-pico/image_fat.c cores/yabause-pico/session_test.c \
  cores/yabause-pico/worker_posix.c emu/saturn/saturn_lk_host.c emu/saturn/saturn_worker.c emu/saturn/saturn_kpa_owner.c \
  emu/saturn/saturn_session.c emu/saturn/saturn_state_file.c emu/gba/emu_ownership.c emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c \
  "$out/owner-cache.o" "${testlibs[@]}" -o "$out/saturn-lk-host-test"
for scenario in normal stack create resume; do
  timeout 120 "${runner[@]}" "$out/saturn-lk-host-test" "$out/saturn-flat-NOT-FOR-FLASHING.image" "$scenario"
done
SATURN_TEST_SLOTS=1 timeout 180 "${runner[@]}" "$out/saturn-lk-host-test" "$out/saturn-flat-NOT-FOR-FLASHING.image" normal
# Descriptor-selected launch uses the exact same core through both direct and
# hardware worker routes. Preserve the explicit-CRC tests above independently.
for route in session host; do
  extra=();sources=();threads=()
  if [[ "$route" == host ]];then
    extra=(-DSATURN_WORKER_TEST -DSATURN_HOST_TEST)
    sources=(cores/yabause-pico/worker_posix.c emu/saturn/saturn_worker.c emu/saturn/saturn_lk_host.c)
    threads=(-pthread)
  fi
  "$compiler" -std=gnu99 -DFAT_WR_LINUX_TEST -pthread -O1 -g -Wall -Wextra -Werror "${threads[@]}" -fsanitize=undefined -fno-sanitize-recover=all \
    -DKONKR_KPA -DSATURN_CARD_TEST "${extra[@]}" -I"$out" -Icores/yabause-pico/test_headers -Iplatform/mt6785/include \
    cores/yabause-pico/image.c cores/yabause-pico/image_fat.c cores/yabause-pico/session_test.c "${sources[@]}" \
    emu/saturn/saturn_kpa_owner.c emu/saturn/saturn_session.c emu/saturn/saturn_state_file.c emu/gba/emu_ownership.c \
    emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c "$out/owner-cache.o" "${testlibs[@]}" -o "$out/saturn-card-$route-test"
  if [[ "$route" == host ]];then
    for scenario in normal stack create resume;do
      timeout 120 "${runner[@]}" "$out/saturn-card-$route-test" "$out/saturn-flat-NOT-FOR-FLASHING.image" "$scenario"
    done
  else
    timeout 120 "${runner[@]}" "$out/saturn-card-$route-test" "$out/saturn-flat-NOT-FOR-FLASHING.image"
  fi
done
cp cores/yabause-pico/production_exports.map "$out/production_exports.map"
(cd "$out" && sha256sum saturn-production-NOT-FOR-FLASHING.so saturn-flat-NOT-FOR-FLASHING.image) > "$out/production-SHA256SUMS"
