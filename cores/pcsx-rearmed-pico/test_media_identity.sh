#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
"${CC:-cc}" -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined \
  cores/pcsx-rearmed-pico/media_identity_test.c cores/pcsx-rearmed-pico/blob_media.c \
  cores/pcsx-rearmed-pico/blob_hash.c emu/ps1/ps1_media.c emu/ps1/ps1_disc.c \
  emu/ps1/ps1_iso.c emu/ps1/ps1_exe.c emu/gba/fat_ro.c emu/gba/fat_wr.c \
  emu/gba/fat_exfat.c -o "$work/media-identity"
for bits in 16 32; do
  python3 cores/geolith-pico/frontend_fixture.py "$work/card.img" "$bits"
  timeout 30 "$work/media-identity" "$work/card.img" | tee "$work/results"
  python3 - "$work/results" <<'PY'
import hashlib, pathlib, struct, sys
results = dict(line.split('=', 1) for line in pathlib.Path(sys.argv[1]).read_text().splitlines() if '=' in line)
domain = b'PS1 media content v1\0'
iso = domain + struct.pack('<4I', 1, 1, 1, 6) + struct.pack('<2I', 6*2048, 2048) + struct.pack('<7I', 0, 6, 1, 0, 0, 0, 0) + bytes(6*2048)
exe = bytearray(2048+16);exe[:8] = b'PS-X EXE'
struct.pack_into('<I', exe, 0x10, 0x80010000);struct.pack_into('<II', exe, 0x18, 0x80010000, 16)
exe[2048:] = bytes(range(16))
flat = domain + struct.pack('<4I', 0, 1, 0, 0) + struct.pack('<2I', len(exe), 0) + exe
assert results['ISO'] == hashlib.sha256(iso).hexdigest()
assert results['EXE'] == hashlib.sha256(flat).hexdigest()
print('Independent Python SHA-256 canonical serialization vectors passed')
PY
done
