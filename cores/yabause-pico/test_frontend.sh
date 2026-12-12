#!/usr/bin/env bash
# Real card scanner and frontend state machine; hardware services are explicit stubs.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/include/lib"
printf '#include <zlib.h>\n' > "$work/include/lib/zlib.h"
mode=${1:-host};compiler=${CC:-cc};runner=();libs=()
case "$mode" in
  host) ;;
  arm-linux) compiler=arm-linux-gnueabi-gcc;runner=(qemu-arm -L /usr/arm-linux-gnueabi);libs=(-Wl,--push-state,--no-as-needed -latomic -Wl,--pop-state) ;;
  *) exit 2 ;;
esac
flags=(-DFAT_WR_LINUX_TEST -pthread -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all)
"$compiler" "${flags[@]}" -DKONKR_KPA -Icores/yabause-pico/test_headers \
  cores/yabause-pico/frontend_test.c emu/saturn/saturn_cart_path.c \
  emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c "${libs[@]}" -o "$work/lifecycle"
for bits in 16 32;do
  python3 cores/geolith-pico/frontend_fixture.py "$work/lifecycle.img" "$bits"
  timeout 30 "${runner[@]}" "$work/lifecycle" "$work/lifecycle.img"
done
# Scanner needs host zlib; both-board host coverage remains required, while
# the actual lifecycle above also executes under ARM QEMU.
if [[ "$mode" != host ]];then exit 0;fi
for board in kpa other;do
  defs=();if [[ "$board" == kpa ]];then defs=(-DKONKR_KPA);fi
  "$compiler" "${flags[@]}" -Wno-unused-parameter -Wno-unused-function \
    -ffunction-sections -fdata-sections "${defs[@]}" -I"$work/include" \
    cores/yabause-pico/frontend_scan_test.c emu/saturn/saturn_cart_path.c \
    emu/gba/sd_fat.c emu/gba/fat_ro.c emu/gba/fat_wr.c emu/gba/fat_exfat.c emu/gba/pico_fold.c \
    -Wl,--gc-sections -lz -o "$work/scan-$board"
  for bits in 16 32;do
    python3 cores/geolith-pico/frontend_fixture.py "$work/scan.img" "$bits"
    timeout 30 "$work/scan-$board" "$work/scan.img"
  done
done
