#!/usr/bin/env python3
"""Exercise the published archive through an isolated temporary extraction."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

from build_package import EMPTY, LK, safe, require, sha


def run(root, status=0, card=False):
    args = [sys.executable, "-I", root / "PRUEFEN.py"]
    if card:
        args += ["--sd", root / "sdcard"]
    env = dict(os.environ, PYTHONUTF8="1", PYTHONIOENCODING="utf-8")
    result = subprocess.run(args, cwd=root.parent, capture_output=True, timeout=60, env=env)
    if result.returncode != status:
        raise ValueError(f"{result.returncode} != {status}: {result.stdout!r} {result.stderr!r}")
    if not status:
        # PRUEFEN.py now always writes UTF-8; print through the raw buffer
        # so a cp1252 console cannot reject umlauts or replacement chars.
        sys.stdout.buffer.write(result.stdout.decode("utf-8", errors="replace").strip().encode("utf-8", "replace") + b"\n")


def test(path):
    digest = sha(path.read_bytes())
    with tempfile.TemporaryDirectory() as d:
        target = Path(d) / "KPA Test"
        with zipfile.ZipFile(path) as z:
            require(z.testzip() is None, "corrupt ZIP")
            seen = set()
            for item in z.infolist():
                name = safe(item.filename.rstrip("/"))
                require(name.casefold() not in seen and item.external_attr >> 28 in (4, 8), name)
                seen.add(name.casefold())
                z.extract(item, target)
        for directory in EMPTY:
            require((target / directory).is_dir() and not list((target / directory).iterdir()), directory)
        sums = target / "SHA256SUMS"
        clean = sums.read_bytes()
        listed = {line.split("  ", 1)[1] for line in clean.decode().splitlines()}
        files = {f.relative_to(target).as_posix() for f in target.rglob("*") if f.is_file()}
        require(listed | {"SHA256SUMS"} == files, "unlisted file")
        require(not (target / "sdcard" / LK).exists(), "LK on SD")
        run(target)
        run(target, card=True)
        if shutil.which("sha256sum"):
            subprocess.run(["sha256sum", "--quiet", "-c", "SHA256SUMS"], check=True, cwd=target)
            subprocess.run(["sha256sum", "--quiet", "-c", "licences/yabause-pico/SHA256SUMS"],
                           check=True, cwd=target / "sdcard")
        # Work only in a freshly extracted temporary copy.
        module = target / "sdcard/cores/saturn.img"
        original = module.read_bytes()
        module.write_bytes(original[:-1] + bytes([original[-1] ^ 1]))
        run(target, 1)
        run(target, 1, True)
        module.write_bytes(original)
        (target / "sdcard/roms/ps1").rmdir()
        run(target, 1)
        (target / "sdcard/roms/ps1").mkdir()
        lk = target / "firmware" / LK
        original = lk.read_bytes()
        lk.unlink()
        run(target, 1)
        run(target, card=True)
        lk.write_bytes(original)
        sums.write_bytes(clean + clean.splitlines()[0] + b"\n")
        run(target, 2)
        sums.write_bytes(clean.replace(b"  TESTPROTOKOLL.txt", b"  ../TESTPROTOKOLL.txt"))
        run(target, 2)
        sums.write_bytes(clean)
        own = target / "sdcard/saves/saturn/Test.bkr"
        own.write_bytes(bytes(range(256))*256)
        before = hashlib.sha256(own.read_bytes()).digest()
        run(target, card=True)
        require(hashlib.sha256(own.read_bytes()).digest() == before, "changed user save")
        require(sha(path.read_bytes()) == digest, "changed source ZIP")
    print("PASS: archive and SD verification, nested sums, six rejections, user save preserved")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    test(parser.parse_args().archive)
