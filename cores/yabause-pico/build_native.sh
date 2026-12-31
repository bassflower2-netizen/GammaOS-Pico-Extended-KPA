#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root"
source_dir=$(realpath "${1:?upstream source}")
out=$(realpath -m "${2:?output directory}")
mode=${3:?host or arm-linux}
compiler=${CC:-cc}; nmtool=nm; runner=(); supportlibs=()
case "$mode" in
  host) ;;
  arm-linux)
    compiler=arm-linux-gnueabi-gcc;nmtool=arm-linux-gnueabi-nm
    runner=(qemu-arm -L /usr/arm-linux-gnueabi)
    # ARM32 libubsan uses 64-bit atomics. Keep its explicit runtime provider
    # even when the linker's default --as-needed sees it before libubsan.
    supportlibs=(-Wl,--push-state,--no-as-needed -latomic -Wl,--pop-state)
    ;;
  *) exit 2 ;;
esac
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 cores/yabause-pico/generate_scsp_tables.py --check
bash cores/geolith-pico/test_rewind_arena.sh "$mode"
bash cores/yabause-pico/test_frontend.sh "$mode"
python3 cores/yabause-pico/prepare_source.py "$source_dir" "$work/source"
includes=(-DHAVE_STDINT_H=1 -D__LIBRETRO__ -I"$work/source/yabause/src" -I"$work/source/yabause/src/libretro/libretro-common/include")
flags=(-std=gnu99 -O1 -g -Wall -Wextra -Werror -ffunction-sections -fdata-sections -fno-sanitize-recover=all -DSATURN_ARENA_TESTING)
"$compiler" "${flags[@]}" "${includes[@]}" -fsanitize=undefined cores/yabause-pico/state_io.c cores/yabause-pico/state_io_test.c "${supportlibs[@]}" -o "$out/state-io-test"
timeout 30 "${runner[@]}" "$out/state-io-test"
"$compiler" "${flags[@]}" -fsanitize=undefined cores/yabause-pico/rtc.c cores/yabause-pico/ticks.c cores/yabause-pico/noise.c cores/yabause-pico/service_capture_test.c "${supportlibs[@]}" -o "$out/service-capture-test"
timeout 30 "${runner[@]}" "$out/service-capture-test"
"$compiler" "${flags[@]}" -fsanitize=undefined cores/yabause-pico/state_envelope.c cores/yabause-pico/state_envelope_test.c "${supportlibs[@]}" -o "$out/state-envelope-test"
timeout 30 "${runner[@]}" "$out/state-envelope-test"
"$compiler" "${flags[@]}" "${includes[@]}" -fsanitize=undefined cores/yabause-pico/rtc.c cores/yabause-pico/ticks.c cores/yabause-pico/noise.c cores/yabause-pico/pad.c cores/yabause-pico/state_envelope.c cores/yabause-pico/state_restore.c cores/yabause-pico/state_restore_test.c "${supportlibs[@]}" -o "$out/state-restore-test"
timeout 30 "${runner[@]}" "$out/state-restore-test"
"$compiler" "${flags[@]}" -fPIC -c cores/yabause-pico/arena.c -o "$out/arena.o"
objects=("$out/arena.o")
# Only bootstrap/fatal code is unprotected; all original core flags remain.
"$compiler" "${flags[@]}" -fPIC -fno-stack-protector -fsanitize=undefined -c cores/yabause-pico/fault.c -o "$out/fault.o"
objects+=("$out/fault.o")
stackflags=(-fstack-protector-all)
if [[ "$mode" == host ]]; then stackflags+=(-mstack-protector-guard=global); fi
"$compiler" "${flags[@]}" "${stackflags[@]}" -c cores/yabause-pico/stack_probe.c -o "$out/stack-probe.o"
"$nmtool" --undefined-only "$out/stack-probe.o" > "$out/stack-probe-imports.txt"
python3 - "$out/stack-probe-imports.txt" <<'PYSTACK'
from pathlib import Path
import sys
names = {line.split()[-1].split('@')[0] for line in Path(sys.argv[1]).read_text().splitlines() if line.split()}
assert {'__stack_chk_guard','__stack_chk_fail'} <= names, 'probe must contain actual compiler-generated stack checks'
PYSTACK
"$compiler" "${flags[@]}" -fno-stack-protector -fsanitize=undefined cores/yabause-pico/fault_test.c "$out/fault.o" "$out/stack-probe.o" -Wl,--wrap=__stack_chk_fail,--wrap=raise "${supportlibs[@]}" -o "$out/fault-test"
timeout 30 "${runner[@]}" "$out/fault-test"
# __builtin_trap() traps as ud2/SIGILL (132) on x86_64 but brk/SIGTRAP
# (133) on AArch64; require the arch-appropriate trap signal either way.
# In arm-linux mode the binary runs under qemu-arm, so the emulated ARM32
# undefined-instruction trap surfaces as SIGILL (132) regardless of host arch.
if [[ "$mode" == arm-linux ]]; then
  trap_status=132
else
  case "$(uname -m)" in aarch64|arm64) trap_status=133 ;; *) trap_status=132 ;; esac
fi
for fault in stack signal direct; do
  if timeout 30 "${runner[@]}" "$out/fault-test" "$fault" > "$out/fault-$fault.txt" 2>&1; then
    echo "Fatal/stack violation returned: $fault" >&2;exit 1
  else
    rc=$?
    test "$rc" -eq "$trap_status" || { echo "Fatal/stack violation did not trap (expected status $trap_status): $fault status=$rc" >&2;exit 1; }
  fi
done
"$nmtool" --undefined-only "$out/fault.o" > "$out/fault-imports.txt"
python3 - "$out/fault-imports.txt" <<'PYFAULT'
from pathlib import Path
import sys
names = {line.split()[-1].split('@')[0] for line in Path(sys.argv[1]).read_text().splitlines() if line.split()}
assert not (names - {'_GLOBAL_OFFSET_TABLE_'}), f'bootstrap/fatal provider must be self-contained: {names}'
print('Saturn owned stack/fatal provider preserves actual compiler stack checks and nonreturning failure without native signal handlers')
PYFAULT

# No builtin/loop-pattern lowering may turn the providers back into libc calls.
"$compiler" "${flags[@]}" -O3 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fPIC -fsanitize=undefined -c cores/yabause-pico/runtime.c -o "$out/runtime.o"
objects+=("$out/runtime.o")
"$compiler" "${flags[@]}" -fsanitize=undefined cores/yabause-pico/runtime_test.c "$out/runtime.o" "${supportlibs[@]}" -o "$out/runtime-test"
timeout 30 "${runner[@]}" "$out/runtime-test"
for fault in copy-overflow string-overflow string-zero abs-min; do
  if timeout 30 "${runner[@]}" "$out/runtime-test" "$fault" > "$out/runtime-$fault.txt" 2>&1; then
    echo "Owned runtime fault returned instead of trapping: $fault" >&2;exit 1
  else
    rc=$?
    test "$rc" -eq "$trap_status" || { echo "Owned runtime fault did not stop with trap signal (expected status $trap_status): $fault status=$rc" >&2;exit 1; }
  fi
done

for source in cores/yabause-pico/engine.c cores/yabause-pico/state_cd.c cores/yabause-pico/state_io.c cores/yabause-pico/state_envelope.c cores/yabause-pico/state_restore.c cores/yabause-pico/lk_api.c cores/yabause-pico/scsp_tables.c cores/yabause-pico/ip_token.c cores/yabause-pico/errors.c cores/yabause-pico/diagnostic.c cores/yabause-pico/noise.c cores/yabause-pico/backup.c cores/yabause-pico/pad.c cores/yabause-pico/ticks.c cores/yabause-pico/rtc.c cores/yabause-pico/bios.c cores/yabause-pico/fat_cd.c emu/gba/fat_ro.c emu/gba/fat_exfat.c \
  emu/ps1/ps1_disc.c emu/ps1/ps1_media.c emu/ps1/ps1_iso.c emu/ps1/ps1_exe.c; do
  object="$out/$(basename "${source%.c}").o"
  "$compiler" "${flags[@]}" "${includes[@]}" -fPIC -fsanitize=undefined -c "$source" -o "$object"
  objects+=("$object")
done
"$compiler" "${flags[@]}" -fsanitize=undefined cores/yabause-pico/arena.c cores/yabause-pico/arena_test.c "${supportlibs[@]}" -o "$out/arena-test"
timeout 30 "${runner[@]}" "$out/arena-test"
shared='-shared -Wl,--no-undefined,-soname,yabause-native-NOT-FOR-FLASHING.so,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free,--wrap=memalign,--wrap=aligned_alloc,--wrap=posix_memalign,--wrap=strdup,--wrap=strndup'
for name in memcpy memmove memset memcmp strlen strcmp strcpy strncpy strcat abs __memcpy_chk __strcpy_chk __memset_chk __memmove_chk __strcat_chk __strncpy_chk __strncat_chk __stack_chk_fail raise; do
  shared+=",--wrap=$name"
done
shared+=" -Wl,--gc-sections,--version-script=$root/cores/yabause-pico/native_exports.map"
make -C "$work/source/yabause/src/libretro" -j"${SATURN_JOBS:-2}" \
  platform=unix CC="$compiler" CXX="$compiler" CC_AS="$compiler" \
  HAVE_SSE=0 HAVE_THREADS=0 HAVE_MUSASHI=1 ENABLE_CHD=0 ENABLE_ZLIB=0 \
  FASTMATH=0 DYNAREC=0 USE_PLAY_JIT=0 \
  DEBUG=0 \
  TARGET="$out/yabause-native-NOT-FOR-FLASHING.so" SHARED="$shared" LIBS="${objects[*]} -fsanitize=undefined ${supportlibs[*]}"
"$nmtool" --undefined-only "$out/runtime.o" > "$out/runtime-imports.txt"
python3 - "$out/runtime-imports.txt" <<'PYRUNTIME'
from pathlib import Path
import sys
names = {line.split()[-1].split('@')[0] for line in Path(sys.argv[1]).read_text().splitlines() if line.split()}
assert not (names & {'memcpy','memmove','memset','memcmp','strlen','strcmp','strcpy','strncpy','strcat','abs','__memcpy_chk','__strcpy_chk','malloc','calloc','realloc','free'}), 'owned runtime recurses to native providers'
print('Saturn owned runtime has no native memory/string/heap provider imports; fortified failures remain nonreturning')
PYRUNTIME
python3 - "$out/yabause-native-NOT-FOR-FLASHING.so" <<'PYMATH'
import subprocess
import sys
needed = subprocess.check_output(['readelf', '-d', sys.argv[1]], text=True)
assert 'Shared library: [libm.so' not in needed, 'engine must not directly depend on native libm'
print('Saturn engine links without a direct native libm dependency; reference math is test-only')
PYMATH
"$nmtool" --undefined-only "$work/source/yabause/src/cs2.c.o" > "$out/ip-imports.txt"
python3 - "$out/ip-imports.txt" <<'PYIP'
from pathlib import Path
import sys
names = {line.split()[-1].split('@')[0] for line in Path(sys.argv[1]).read_text().splitlines() if line.split()}
assert 'SaturnOwnedIPToken' in names, 'actual CS2 must consume field-bounded owned IP tokens'
assert not (names & {'scanf','sscanf','fscanf','vscanf','vsscanf','vfscanf','__isoc99_sscanf'}), 'native formatted IP input survived'
print('Saturn actual CS2 object consumes field-bounded owned IP tokens without native formatted input')
PYIP
"$compiler" "${flags[@]}" -fsanitize=undefined cores/yabause-pico/ip_token.c cores/yabause-pico/ip_token_test.c "${supportlibs[@]}" -o "$out/ip-token-test"
timeout 30 "${runner[@]}" "$out/ip-token-test"
"$nmtool" --undefined-only "$work/source/yabause/src/osdcore.c.o" > "$out/osd-imports.txt"
python3 - "$out/osd-imports.txt" <<'PYOSD'
from pathlib import Path
import sys
names = {line.split()[-1].split('@')[0] for line in Path(sys.argv[1]).read_text().splitlines() if line.split()}
assert 'SaturnOwnedErrorV' in names, 'actual OSD must consume bounded owned status'
assert not (names & {'malloc','calloc','realloc','free','strdup','sprintf','vsprintf','snprintf','vsnprintf'}), 'native OSD heap/format path survived'
print('Saturn actual OSD object routes status through bounded owned formatting without heap text')
PYOSD
"$nmtool" --undefined-only "$work/source/yabause/src/error.c.o" > "$out/error-imports.txt"
"$nmtool" --undefined-only "$out/errors.o" >> "$out/error-imports.txt"
python3 - "$out/error-imports.txt" <<'PYERROR'
from pathlib import Path
import sys
names = {line.split()[-1].split('@')[0] for line in Path(sys.argv[1]).read_text().splitlines() if line.split()}
assert {'SaturnOwnedError','SaturnOwnedErrorV','SaturnOwnedDiagnostic'} <= names, 'actual core errors must consume owned construction'
forbidden = {'malloc','calloc','realloc','free','__wrap_malloc','__wrap_free','sprintf','vsprintf','snprintf','vsnprintf','printf','fprintf','puts','putchar'}
assert not (names & forbidden), f'native error allocation/formatting survived: {names & forbidden}'
print('Saturn actual error object and owned builder use no heap/native formatting/output')
PYERROR
"$nmtool" --undefined-only "$work/source/yabause/src/libretro/libretro.c.o" > "$out/diagnostic-imports.txt"
if ! grep -Eq '[[:space:]]U[[:space:]]+SaturnOwnedDiagnostic$' "$out/diagnostic-imports.txt"; then
  echo "Actual native error frontend must consume owned diagnostics" >&2;exit 1
fi
"$nmtool" --undefined-only "$work/source/yabause/src/scsp.c.o" > "$out/noise-imports.txt"
python3 - "$out/noise-imports.txt" <<'PYNOISE'
from pathlib import Path
import sys
names = {line.split()[-1].split('@')[0] for line in Path(sys.argv[1]).read_text().splitlines() if line.split()}
assert {'SaturnOwnedNoise','SaturnOwnedSCSPAttack','SaturnOwnedSCSPLevel'} <= names, 'actual SCSP must consume owned noise and immutable math tables'
assert not (names & {'rand','srand','random','srandom','rand_r','random_r','getrandom','getentropy','pow','powf','powl'}), 'SCSP native entropy/math import survived'
print('Saturn actual SCSP object consumes owned noise without native random/entropy services')
PYNOISE
"$nmtool" --undefined-only "$work/source/yabause/src/cs0.c.o" > "$out/cartridge-imports.txt"
if grep -Eq '(fopen|fclose|fread|fwrite|fseek|ftell|T123Load|T123Save|Netlink|JapModem)' "$out/cartridge-imports.txt"; then
  echo "Selected cartridge retains native file/modem dependencies" >&2;exit 1
fi
"$nmtool" --undefined-only "$work/source/yabause/src/smpc.c.o" > "$out/smpc-imports.txt"
python3 - "$out/smpc-imports.txt" <<'PY'
from pathlib import Path
import sys
names = {line.split()[-1].split('@')[0] for line in Path(sys.argv[1]).read_text().splitlines() if line.split()}
assert 'SaturnOwnedRtc' in names, 'SMPC must consume the owned RTC'
forbidden = {'time','time64','__time64','localtime','localtime_r','__localtime64_r','gmtime','gmtime_r','gettimeofday','clock_gettime'}
assert not (names & forbidden), f'SMPC still imports native RTC services: {names & forbidden}'
print('Saturn actual SMPC object consumes owned RTC without native time/calendar imports')
PY
"$nmtool" --undefined-only "$work/source/yabause/src/yabause.c.o" > "$out/ticks-imports.txt"
python3 - "$out/ticks-imports.txt" <<'PY'
from pathlib import Path
import sys
names = {line.split()[-1].split('@')[0] for line in Path(sys.argv[1]).read_text().splitlines() if line.split()}
assert 'SaturnOwnedTicks' in names, 'scheduler must consume the owned ticks'
forbidden = {'gettimeofday','__gettimeofday64','clock_gettime','__clock_gettime64','clock','time','QueryPerformanceCounter','SDL_GetTicks'}
assert not (names & forbidden), f'scheduler still imports native ticks: {names & forbidden}'
assert 'T123Save' not in names, 'owned backup must not use implicit native file saves'
print('Saturn actual scheduler object consumes owned ticks without native clock imports')
PY
"$nmtool" -D --undefined-only "$out/yabause-native-NOT-FOR-FLASHING.so" > "$out/imports.txt"
"$nmtool" -D --defined-only "$out/yabause-native-NOT-FOR-FLASHING.so" > "$out/exports.txt"
python3 - "$out/imports.txt" "$out/exports.txt" cores/yabause-pico/native_exports.map "$nmtool" "$out/yabause-native-NOT-FOR-FLASHING.so" <<'PY'
from pathlib import Path
import re
import subprocess
import sys
names = {line.split()[-1].split('@')[0] for line in Path(sys.argv[1]).read_text().splitlines() if line.split()}
forbidden = {'malloc','calloc','realloc','free','memalign','aligned_alloc','posix_memalign','strdup','strndup','__strdup','__libc_malloc','__libc_calloc','__libc_realloc','__libc_free'}
assert not (names & forbidden), f'unwrapped engine allocator: {names & forbidden}'
native_frontend = {'raise','__stack_chk_guard','__stack_chk_fail','memcpy','memmove','memset','memcmp','strlen','strcmp','strcpy','strncpy','strcat','abs','__memcpy_chk','__strcpy_chk','pow','powf','powl','exp','expf','expl','log','logf','logl','scanf','sscanf','fscanf','vscanf','vsscanf','vfscanf','__isoc99_sscanf','__isoc99_scanf','__isoc99_fscanf','__isoc99_vsscanf','printf','putchar','puts','fprintf','vfprintf','vprintf','sprintf','vsprintf','snprintf','vsnprintf','__printf_chk','__sprintf_chk','__vsprintf_chk','rand','srand','random','srandom','rand_r','random_r','getrandom','getentropy','fopen','fopen64','freopen','freopen64','fclose','fread','fwrite','fseek','fseeko','fseeko64','ftell','ftello','ftello64','fflush','open','open64','close','read','write','lseek','lseek64','stat','stat64','fstat','fstat64','mkdir','opendir','readdir','readdir64','closedir','popen','pclose','remove','rename','ftruncate','gettimeofday','clock_gettime','clock','time','localtime','localtime_r','setlocale','mbstowcs','wcstombs'}
assert not (names & native_frontend), f'unused native frontend imports survived: {names & native_frontend}'
exports = {line.split()[-1].split('@')[0] for line in Path(sys.argv[2]).read_text().splitlines() if line.split()}
expected = set(re.findall(r'^\s+([A-Za-z_][A-Za-z_0-9]*);$', Path(sys.argv[3]).read_text(), re.M))
assert exports == expected, f'native export mismatch: missing={expected-exports}, extra={exports-expected}'
linked = {line.split()[-1] for line in subprocess.check_output([sys.argv[4], '--defined-only', sys.argv[5]], text=True).splitlines() if line.split()}
removed = {'ISOCD','PERLIBRETROJoy','SH2DebugInterpreter','DoMovie','init_disk_control_interface','retro_load_game','retro_run','filestream_open','LoadSH1Rom','LoadMpegRom','T123Load','T123Save'}
assert not (linked & removed), f'unused native frontend survived section collection: {linked & removed}'
print(f'Saturn closed native engine profile: {len(exports)} explicit exports; no native file/directory/process/descriptor/clock frontend imports; all direct heap calls use owned arena')
PY
"$compiler" "${flags[@]}" "${includes[@]}" -fsanitize=undefined \
  cores/yabause-pico/native_test.c \
  -lm \
  -L"$out" -l:yabause-native-NOT-FOR-FLASHING.so '-Wl,-rpath,$ORIGIN' "${supportlibs[@]}" -o "$out/saturn-native-test"
timeout 60 "${runner[@]}" "$out/saturn-native-test"
"$compiler" "${flags[@]}" "${includes[@]}" -fsanitize=undefined \
  cores/yabause-pico/replay_test.c \
  -L"$out" -l:yabause-native-NOT-FOR-FLASHING.so '-Wl,-rpath,$ORIGIN' "${supportlibs[@]}" -o "$out/saturn-replay-test"
timeout 120 "${runner[@]}" "$out/saturn-replay-test"
"$compiler" "${flags[@]}" -fsanitize=undefined \
  cores/yabause-pico/failure_test.c "${includes[@]}" \
  -L"$out" -l:yabause-native-NOT-FOR-FLASHING.so '-Wl,-rpath,$ORIGIN' "${supportlibs[@]}" -o "$out/saturn-failure-test"
timeout 120 "${runner[@]}" "$out/saturn-failure-test"
timeout 30 "${runner[@]}" "$out/saturn-failure-test" ownership
timeout 120 "${runner[@]}" "$out/saturn-failure-test" ramcart
"$compiler" "${flags[@]}" -fsanitize=undefined "${includes[@]}" \
  cores/yabause-pico/cd_test.c \
  -L"$out" -l:yabause-native-NOT-FOR-FLASHING.so '-Wl,-rpath,$ORIGIN' "${supportlibs[@]}" -o "$out/saturn-cd-test"
timeout 120 "${runner[@]}" "$out/saturn-cd-test"
"$compiler" "${flags[@]}" -fsanitize=undefined \
  cores/yabause-pico/lk_api_test.c \
  -L"$out" -l:yabause-native-NOT-FOR-FLASHING.so '-Wl,-rpath,$ORIGIN' "${supportlibs[@]}" -o "$out/saturn-lk-api-test"
timeout 60 "${runner[@]}" "$out/saturn-lk-api-test"
"$compiler" "${flags[@]}" -DFAT_WR_LINUX_TEST -pthread -fsanitize=undefined \
  cores/yabause-pico/state_file_test.c emu/saturn/saturn_state_file.c \
  emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c "${supportlibs[@]}" -o "$out/saturn-state-file-test"
timeout 120 "${runner[@]}" "$out/saturn-state-file-test"
bash cores/yabause-pico/build_production.sh "$source_dir" "$out/production" "$mode"
# Deliver corresponding source and notices with the native inventory. Upstream
# yabauseut disc/boot binaries are not engine dependencies and are not packaged.
python3 - "$source_dir" "$work/reproduce" <<'PY'
import json
from pathlib import Path
import shutil
import sys
original, bundle = map(Path, sys.argv[1:])
adapter = Path('cores/yabause-pico')
manifest = json.loads((adapter / 'upstream.json').read_text())
for entry in manifest['files']:
    dest = bundle / 'upstream' / entry['path']
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(original / entry['path'], dest)
dest = bundle / adapter
dest.mkdir(parents=True)
for source in adapter.iterdir():
    if source.is_file() and source.suffix in {'.c','.h','.py','.sh','.json','.md','.map'}:
        shutil.copy2(source, dest / source.name)
for name in ['emu/gba/fat_ro.c','emu/gba/fat_ro.h','emu/gba/fat_exfat.c','emu/gba/fat_exfat.h',
             'emu/ps1/ps1_disc.c','emu/ps1/ps1_disc.h','emu/ps1/ps1_media.c','emu/ps1/ps1_media.h',
             'emu/ps1/ps1_iso.c','emu/ps1/ps1_iso.h','emu/ps1/ps1_exe.c','emu/ps1/ps1_exe.h',
             'emu/gba/core_file.c','emu/gba/core_file.h','emu/gba/emu_ownership.c','emu/gba/emu_ownership.h',
             'emu/ayaneo_rewind.h','emu/pico.mk','emu/saturn/saturn_kpa_owner.c','emu/saturn/saturn_kpa_owner.h',
             'emu/saturn/saturn_session.c','emu/saturn/saturn_session.h',
             'emu/saturn/saturn_state_file.c','emu/saturn/saturn_state_file.h',
             'emu/saturn/saturn_lk_host.c','emu/saturn/saturn_lk_host.h','emu/gba/card_writer.h',
             'emu/saturn/saturn_sd_run.c','emu/saturn/saturn_sd_run.h',
             'emu/saturn/saturn_cart_path.c','emu/saturn/saturn_cart_path.h',
             'emu/gba/sd_fat.c','emu/gba/sd_fat.h','emu/gba/pico_systems.h',
             'emu/gba/pico_input.c','emu/gba/pico_input.h','emu/gba/pico_input_test.c','emu/gba/pico_input_test.sh',
             'emu/gba/pico_igm.h','emu/gba/pico_i18n.h','emu/gba/pico_clock.h','emu/gba/rom_archive.h','emu/gba/gba_sd_save.h',
             'emu/gba/fat_wr.c','emu/gba/fat_wr.h','emu/gba/pico_fold.c','emu/gba/pico_fold.h','emu/gba/pico_libmem.h',
             'emu/gba/pico_current.c','emu/gba/gba_snes_menu.c',
             'tools/ayaneo/pico_current/saturn_art.py','tools/ayaneo/pico_current/build_pack.py',
             'tools/ayaneo/snes/pack_snes.py','tools/ayaneo/gba/make_sdcard.sh',
             'cores/geolith-pico/frontend_fixture.py','cores/geolith-pico/check_menu_assets.py','emu/gba/menu/snes_menu.h',
             'platform/mt6785/include/platform/pico_bt.h','include/stdint.h',
             'tools/ayaneo/gba/build_sdcard.py','emu/gba/emu_stack.h','emu/gba/emu_stack_slots.h',
             'emu/saturn/saturn_boot.c','emu/saturn/saturn_boot.h','emu/gba/gba_driver.c',
             'platform/common/pico/ayaneo_rewind.c','cores/geolith-pico/rewind_arena_test.c',
             'cores/geolith-pico/test_rewind_arena.sh','emu/saturn/saturn_worker.c','emu/saturn/saturn_worker.h',
             'cores/yabause-pico/test_headers/kernel/thread.h','cores/yabause-pico/test_headers/kernel/event.h']:
    source = Path(name)
    dest = bundle / source
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, dest)
PY
tar -czf "$out/corresponding-source-NOT-FOR-FLASHING.tar.gz" -C "$work/reproduce" upstream cores emu platform include tools
if tar -tzf "$out/corresponding-source-NOT-FOR-FLASHING.tar.gz" | grep -Ei '\.(bin|rom|iso|cue|chd)$'; then
  echo 'Unexpected media in source artifact' >&2;exit 1
fi
cp cores/yabause-pico/upstream.json "$out/upstream.json"
cp "$work/source/yabause/COPYING" "$out/COPYING"
(cd "$out" && sha256sum yabause-native-NOT-FOR-FLASHING.so corresponding-source-NOT-FOR-FLASHING.tar.gz) > "$out/SHA256SUMS"
