#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/include/lib"
printf '#include <zlib.h>\n' > "$work/include/lib/zlib.h"
for board in kpa other; do
    flags=()
    if [ "$board" = kpa ]; then flags+=(-DKONKR_KPA); fi
    "${CC:-cc}" -std=c99 -O1 -g -Wall -Wextra -Wno-unused-parameter \
        -Wno-unused-function -ffunction-sections -fdata-sections -fsanitize=undefined \
        "${flags[@]}" -I"$work/include" cores/geolith-pico/frontend_test.c \
        emu/gba/sd_fat.c emu/gba/fat_ro.c emu/gba/fat_wr.c \
        emu/gba/fat_exfat.c emu/gba/pico_fold.c emu/neo/geo_state_menu.c \
        emu/neo/geo_cart_path.c cores/geolith-pico/sd_save.c \
        -Wl,--gc-sections -lz -o "$work/frontend-$board"
    for bits in 16 32; do
        python3 cores/geolith-pico/frontend_fixture.py "$work/card.img" "$bits"
        "$work/frontend-$board" "$work/card.img"
    done
done
python3 cores/geolith-pico/mode_persistence_test.py
