#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/include/kernel"
cat > "$work/include/kernel/thread.h" <<'H'
void enter_critical_section(void);
void exit_critical_section(void);
H
"${CC:-cc}" -std=c99 -O2 -Wall -Wextra -Werror -DKONKR_KPA \
    -I"$work/include" -Iplatform/mt6785/include \
    cores/geolith-pico/kpa_owner_test.c emu/gba/emu_ownership.c \
    emu/neo/geo_kpa_owner.c -o "$work/owner-test"
"$work/owner-test"
