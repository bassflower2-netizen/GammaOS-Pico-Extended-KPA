#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
"${CC:-cc}" -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=undefined \
  cores/pcsx-rearmed-pico/state_file_test.c emu/ps1/ps1_state_file.c \
  cores/pcsx-rearmed-pico/blob_hash.c -o "$work/state-file"
timeout 30 "$work/state-file" "$work/export.ps1"
python3 - "$work/export.ps1" <<'PY'
import hashlib, pathlib, struct, sys
body = bytes(range(256))*16
header = bytearray(256); header[:8] = b'PS1STATE'
struct.pack_into('<10I', header, 8, 1, 256, 256+len(body), len(body), 8, 1, 1, 1, 3, 1)
header[48:80] = bytes(range(32)); header[80:112] = bytes(range(128, 160))
header[112:144] = hashlib.sha256(body).digest()
header[144:176] = hashlib.sha256(header).digest()
assert pathlib.Path(sys.argv[1]).read_bytes() == header+body
print('Independent Python LE export header/body SHA-256 and exact length vector passed')
PY
