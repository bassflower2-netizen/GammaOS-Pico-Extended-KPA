#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/include/platform" "$work/include/arch/arm" "$work/include/kernel"
compiler=${CC:-cc};runner=();arch=()
case "${1:-host}" in
  host) ;;
  arm-linux) compiler=arm-linux-gnueabi-gcc;arch=(-marm -march=armv7-a -mfloat-abi=soft -static);runner=(qemu-arm) ;;
  *) exit 2 ;;
esac
cat > "$work/include/kernel/thread.h" <<'H'
#include <stddef.h>
typedef int (*thread_start_routine)(void *);
typedef struct { unsigned value; } thread_t;
thread_t *thread_create(const char *,thread_start_routine,void *,int,unsigned int);
thread_t *thread_create_on_stack(const char *,thread_start_routine,void *,int,void *,unsigned int);
H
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
"$compiler" "${arch[@]}" -std=c99 -O2 -Wall -Wextra -Werror -DKONKR_KPA \
    -ffunction-sections -fdata-sections -I"$work/include" \
    cores/geolith-pico/rewind_arena_test.c platform/common/pico/ayaneo_rewind.c \
    -Wl,--gc-sections -o "$work/arena-test"
for scenario in ordinary reserved shared small late failed-map saturn saturn-small saturn-late saturn-failed-map saturn-tight saturn-edge; do
    timeout 30 "${runner[@]}" "$work/arena-test" "$scenario"
done
