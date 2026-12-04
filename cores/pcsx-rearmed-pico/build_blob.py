#!/usr/bin/env python3
"""Link the complete production machine with private newlib and real FAT reads."""
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

out = Path(sys.argv[1]).resolve()
src = Path(sys.argv[2]).resolve()
objects = [Path(p).resolve() for p in sys.argv[3:]]
root = Path(__file__).resolve().parents[2]
core = Path(__file__).resolve().parent
assert len(objects) >= 52 and all(p.is_file() for p in objects)
arch = ["-marm", "-march=armv7-a", "-mfloat-abi=soft"]
flags = ["-std=gnu11", "-Os", "-g", "-Wall", "-Wextra", "-Werror", "-ffreestanding", "-fno-builtin", "-DPCSX_BLOB_NEWLIB", "-DDRC_DISABLE"]

def run(args):
    return subprocess.check_output(args, text=True)

subprocess.run([sys.executable, str(core / "blob_identity.py"), str(out), *map(str, objects)], check=True)
for source in [core / "blob_entry.c", core / "blob_runtime.c", core / "blob_hash.c", core / "blob_media.c", root / "emu/ps1/ps1_state_file.c", root / "emu/gba/fat_ro.c", root / "emu/gba/fat_exfat.c"]:
    obj = out / ("flat_" + source.stem + ".o")
    subprocess.run(["arm-none-eabi-gcc", *arch, *flags, "-I" + str(out), "-isystem", str(src),
                    "-isystem", str(src / "include"), "-isystem", str(src / "libpcsxcore"),
                    "-c", str(source), "-o", str(obj)], check=True)
    objects.append(obj)
elf = out / "pcsx-flat-NOT-FOR-FLASHING.elf"
subprocess.run(["arm-none-eabi-gcc", *arch, "-nostdlib", "-static", "-Wl,--no-undefined",
                "-Wl,-T," + str(core / "blob.ld"), "-Wl,-Map," + str(out / "pcsx-flat.map"),
                "-o", str(elf), *map(str, objects), "-Wl,--start-group", "-lc", "-lm", "-lgcc", "-Wl,--end-group"], check=True)
imports = run(["arm-none-eabi-nm", "-u", str(elf)])
assert not imports.strip(), imports
exports = run(["arm-none-eabi-nm", "--defined-only", str(elf)])
names = {line.split()[-1] for line in exports.splitlines() if line.strip()}
assert {"ps1_blob_entry", "psxInt", "pcsx_pico_machine_close", "pcsx_pico_snapshot_restore", "fat_open", "fat_read", "_sbrk"} <= names
assert not any(n.startswith(("pcsx_probe_", "__wrap_")) for n in names)
assert not {"BiosBootBypass", "MiscShutdown"} & names
blob = out / "pcsx-flat-NOT-FOR-FLASHING.blob"
subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", str(elf), str(blob)], check=True)
data = blob.read_bytes()
magic, version, entry, load, span = struct.unpack_from("<5I", data)
assert magic == 0x31585350 and version == 7 and 20 <= entry < load == len(data) <= span <= 0x1000000 and entry % 4 == 0
(out / "flat-imports.txt").write_text(imports)
(out / "flat-exports.txt").write_text(exports)
(out / "flat-layout.json").write_text(json.dumps({"abi": version, "entry": entry, "load": load, "span": span,
    "sha256": hashlib.sha256(data).hexdigest(), "production_objects": len(objects), "unresolved": []}, indent=2) + "\n")
for source, name in [("avb_sha256.c", "SHA256-source-and-notice.c"), ("avb_sha.h", "SHA256-header-and-notice.h")]:
    (out / name).write_bytes((root / "platform/common/avb/libavb" / source).read_bytes())
print(f"PS1 freestanding flat overlay linked: {load} bytes, span {span}, zero unresolved imports")
