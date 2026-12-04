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
  -I"$out/lk-headers" -fsyntax-only emu/ps1/ps1_exe.c emu/ps1/ps1_cards.c emu/ps1/ps1_disc.c emu/ps1/ps1_iso.c emu/ps1/ps1_media.c emu/ps1/ps1_session.c emu/ps1/ps1_video.c
"${CC:-gcc}" -std=gnu99 -Wall -Wextra -Werror -ffreestanding -DKONKR_KPA \
  -I"$out/lk-headers" -Iplatform/mt6785/include -fsyntax-only emu/ps1/ps1_kpa_owner.c
mkdir -p "$out/lk-headers/kernel"
cp cores/pcsx-rearmed-pico/test_headers/kernel/thread.h "$out/lk-headers/kernel/"
# Opaque LK event shape for syntax only, without host pthread/libc headers.
cat > "$out/lk-headers/kernel/event.h" <<'H'
#include <kernel/thread.h>
typedef struct { int state; } event_t;
#define EVENT_FLAG_AUTOUNSIGNAL 1
void event_init(event_t *,bool,unsigned);
int event_wait(event_t *);
int event_signal(event_t *,bool);
H
cat > "$out/lk-headers/debug.h" <<'H'
#define INFO 1
void dputc(int,char);
void panic(const char *,...) __attribute__((noreturn));
H
"${CC:-gcc}" -std=gnu99 -Wall -Wextra -Werror -ffreestanding -DKONKR_KPA \
  -I"$out/lk-headers" -Icores/pcsx-rearmed-pico/test_headers -Iplatform/mt6785/include \
  -fsyntax-only emu/ps1/ps1_lk_host.c emu/ps1/ps1_worker.c
"${CC:-gcc}" -std=gnu99 -O2 -Wall -Wextra -Werror -DFAT_WR_LINUX_TEST -pthread \
  cores/pcsx-rearmed-pico/exe_test.c emu/ps1/ps1_exe.c \
  emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c -o "$out/exe-test"
for bits in 16 32; do
  python3 cores/geolith-pico/frontend_fixture.py "$out/fat$bits.img" "$bits"
  timeout 30 "$out/exe-test" "$out/fat$bits.img"
done
