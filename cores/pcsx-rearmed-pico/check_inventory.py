#!/usr/bin/env python3
"""Require the real CPU/loader exports and report every remaining provider."""
import json
from pathlib import Path
import re
import sys

out = Path(sys.argv[1])
imports = sorted({line.split()[-1] for line in (out / "imports.txt").read_text().splitlines() if line.strip()})
exports = {line.split()[-1] for line in (out / "exports.txt").read_text().splitlines() if line.strip()}
required = {"psxInit", "psxRegs", "psxInt", "psxMemInit", "psxMemRead32",
            "gteRTPS_sf1lm0", "pcsx_pico_load_exe", "ps1_exe_load", "ps1_exe_inspect"}
if required - exports:
    raise SystemExit(f"Missing actual CPU/loader exports: {sorted(required - exports)}")
for symbol in imports:
    if re.match(r"(?:mmap|munmap|mprotect|dlopen|dlsym|pthread_.*|lightrec_.*|psxRec)$", symbol):
        raise SystemExit(f"Unexpected OS/dynarec dependency: {symbol}")
elf = (out / "elf.txt").read_text()
if not re.search(r"Machine:\s+ARM\b", elf) or "Tag_ABI_VFP_args" in elf:
    raise SystemExit("Expected native ARM object with soft-float calling convention")
if not re.search(r"Type:\s+REL\b", elf):
    raise SystemExit("Expected a relocatable inventory object")
providers = {
    "fat": [s for s in imports if s == "fat_read"],
    "runtime": [s for s in imports if s.startswith("__") or s in {
        "calloc", "malloc", "free", "memset", "memcpy", "strcmp", "snprintf", "crc32"}],
    "file_io": [s for s in imports if s in {"fopen", "fread", "fclose"}],
    "machine_frontend": [],
}
seen = {s for group in providers.values() for s in group}
providers["machine_frontend"] = [s for s in imports if s not in seen]
(out / "providers.json").write_text(json.dumps({
    "stage": "CPU-only; no runnable overlay or device session",
    "required_exports": sorted(required), "unresolved_providers": providers,
}, indent=2) + "\n")
print(f"PCSX native inventory: {len(required)} required exports, {len(imports)} explicit pending imports")
