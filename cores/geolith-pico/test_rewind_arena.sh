#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/include/platform" "$work/include/arch/arm"
cat > "$work/include/platform/mt_typedefs.h" <<'H'
#include <stdint.h>
#include <stddef.h>
typedef uintptr_t addr_t;
typedef uintptr_t vaddr_t;
H
cat > "$work/include/platform/boot_mode.h" <<'H'
#include <stdint.h>
typedef struct { uint64_t start, size; } test_mblock;
typedef struct { unsigned int mblock_num; test_mblock mblock[128]; } mblock_info_t;
typedef struct { mblock_info_t mblock_info; } BOOT_ARGUMENT;
H
cat > "$work/include/arch/arm/mmu.h" <<'H'
#include <stdint.h>
#include <stddef.h>
typedef uintptr_t vaddr_t;
#define SECTION_SIZE 0x200000u
#define MMU_MEMORY_TYPE_NORMAL_WRITE_BACK 1u
#define MMU_MEMORY_AP_P_RW_U_NA 2u
int arch_mmu_map(uint64_t, vaddr_t, unsigned int, unsigned int);
H
printf '#include <stdio.h>\n' > "$work/include/printf.h"
cp platform/mt6785/include/platform/pico_bt.h "$work/include/platform/"
"${CC:-cc}" -std=c99 -O2 -Wall -Wextra -DKONKR_KPA \
    -ffunction-sections -fdata-sections -I"$work/include" \
    cores/geolith-pico/rewind_arena_test.c platform/common/pico/ayaneo_rewind.c \
    -Wl,--gc-sections -o "$work/arena-test"
for scenario in ordinary reserved shared small late failed-map; do
    "$work/arena-test" "$scenario"
done
