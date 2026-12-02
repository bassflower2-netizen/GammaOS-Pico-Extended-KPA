#!/usr/bin/env python3
"""Verify the pinned, unmodified PCSX CPU source closure used by the port."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys

manifest = json.loads(Path(__file__).with_name("upstream.json").read_text())
root = Path(sys.argv[1]).resolve()
if (root / ".git").exists():
    actual = subprocess.check_output(
        ["git", "-C", str(root), "rev-parse", "HEAD"], text=True).strip()
    if actual != manifest["commit"]:
        raise SystemExit(f"PCSX checkout is {actual}, expected {manifest['commit']}")
for name, expected in manifest["files"].items():
    content = (root / name).read_text().rstrip() + "\n"
    actual = hashlib.sha256(content.encode()).hexdigest()
    if actual != expected:
        raise SystemExit(f"PCSX pinned source mismatch: {name}")
print(f"PCSX {manifest['commit']}: {len(manifest['files'])} source/license hashes verified")
