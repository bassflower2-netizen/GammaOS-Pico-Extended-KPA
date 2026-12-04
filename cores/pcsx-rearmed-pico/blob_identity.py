#!/usr/bin/env python3
"""Bind snapshots to these production objects and the actual overlay sources."""
import hashlib
import json
from pathlib import Path
import sys

out = Path(sys.argv[1]).resolve()
objects = [Path(p).resolve() for p in sys.argv[2:]]
assert len(objects) >= 52 and all(p.is_file() for p in objects)
core = Path(__file__).resolve().parent
root = core.parents[1]
sources = sorted(p for p in core.iterdir() if p.suffix in {".c", ".h", ".py", ".sh", ".ld", ".json"})
sources += [root / "platform/common/avb/libavb" / p for p in ["avb_sha256.c", "avb_sha.h"]]
sources += [root / "emu/gba" / p for p in ["fat_ro.c", "fat_ro.h", "fat_exfat.c", "fat_exfat.h"]]
sources += [root / "emu/ps1" / p for p in ["ps1_state_file.c", "ps1_state_file.h"]]
h = hashlib.sha256(b"PS1 executable overlay snapshot build v1\0")
inventory = []
for p in objects + sources:
    name = p.name if p in objects else str(p.relative_to(root))
    digest = hashlib.sha256(p.read_bytes()).digest()
    h.update(name.encode() + b"\0" + digest)
    inventory.append({"path": name, "sha256": digest.hex()})
identity = h.digest()
(out / "blob_build_id.h").write_text("#define PS1_BLOB_BUILD_ID {" + ",".join(hex(b) for b in identity) + "}\n")
(out / "blob-build-id.json").write_text(json.dumps({"build": identity.hex(), "inputs": inventory}, indent=2) + "\n")
print("PS1 overlay production build identity: " + identity.hex())
