#!/usr/bin/env bash
# The same opt-in packaging contract runs locally and on the actual native blob.
set -euo pipefail
cd "$(dirname "$0")/../.."
blob=${1:?path to the tested Geolith ABI 3 blob}
test -s "$blob"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
pack="$work/menu.pack"
out="$work/card"
printf 'synthetic menu pack for packaging test only' > "$pack"
python3 tools/ayaneo/gba/build_sdcard.py "$pack" "$out" --core "geolith-pico=$blob"
cmp "$blob" "$out/cores/geolith-pico.blob"
test -d "$out/roms/neo"
test -z "$(ls -A "$out/roms/neo")"
for mode in MVS AES; do
    test -d "$out/saves/neo/$mode"
    test -d "$out/states/neo/$mode"
    test -d "$out/states/neo/index/$mode"
done
test -z "$(find "$out/saves/neo" "$out/states/neo" -type f -print -quit)"
grep -Fq 'plain .neo files in /roms/neo, no archives' "$out/bios/README.txt"
grep -Fq 'Choose MVS/AES in Settings before launch' "$out/bios/README.txt"
grep -Fq '/saves/neo/MVS or AES' "$out/bios/README.txt"
grep -Fq '/states/neo/index' "$out/bios/README.txt"
if grep -Fq 'game menu launch is not enabled' "$out/bios/README.txt"; then
    echo 'Stale Neo Geo launch instructions in the delivered template' >&2
    exit 1
fi
test "$(find "$out/bios" -type f | wc -l)" -eq 1
printf 'keep' > "$out/sentinel"
python3 - "$blob" "$work" <<'PY'
import pathlib, struct, sys
b = pathlib.Path(sys.argv[1]).read_bytes()
d = pathlib.Path(sys.argv[2])
for name, off, value in [('magic',0,0), ('version',4,2), ('entry',8,21), ('span',16,0x1000001)]:
    a = bytearray(b)
    struct.pack_into('<I', a, off, value)
    (d / ('bad-geo-' + name)).write_bytes(a)
(d / 'bad-geo-short').write_bytes(b[:-1])
(d / 'bad-geo-extra').write_bytes(b+b'x')
PY
for bad in "$work"/bad-geo-*; do
    if python3 tools/ayaneo/gba/build_sdcard.py "$pack" "$out" --core "geolith-pico=$bad"; then
        echo "Unexpectedly accepted $bad" >&2
        exit 1
    fi
    test "$(cat "$out/sentinel")" = keep
    cmp "$blob" "$out/cores/geolith-pico.blob"
done
python3 tools/ayaneo/gba/build_sdcard.py "$pack" "$out"
test ! -e "$out/cores/geolith-pico.blob"
test ! -e "$out/roms/neo"
test ! -e "$out/saves/neo"
test ! -e "$out/states/neo"
echo 'Neo Geo opt-in SD packaging, AES/MVS storage, guide, rejected inputs and prior-output preservation passed'
