"""PS1 packager ABI bounds and preservation of output on invalid input."""
import importlib.util
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
script = root / "tools/ayaneo/gba/build_sdcard.py"
spec = importlib.util.spec_from_file_location("sdcard", script)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


def blob(magic=0x31585350, abi=8, entry=20, load=512, span=1024):
    # Header-only synthetic packaging fixture; never executed as a core.
    return struct.pack("<5I", magic, abi, entry, load, span) + bytes(492)


assert module.check_core("pcsx-rearmed-pico", blob()) == 8
bad = [blob(abi=4), blob(abi=5), blob(abi=6), blob(abi=7), blob(abi=9), blob(magic=0), blob(entry=21),
       blob(entry=512), blob(load=511), blob(span=511), blob(span=0x1000004)]
with tempfile.TemporaryDirectory() as work:
    w = Path(work)
    pack, core, out = w / "pack", w / "core", w / "out"
    pack.write_bytes(b"synthetic menu packaging fixture")
    out.mkdir()
    marker = out / "keep"
    marker.write_text("keep prior output on invalid core")
    command = [sys.executable, str(script), str(pack), str(out),
               "--core", f"pcsx-rearmed-pico={core}"]
    for data in bad:
        core.write_bytes(data)
        p = subprocess.run(command, capture_output=True, text=True, timeout=30)
        assert p.returncode and marker.is_file(), p.stderr
    core.write_bytes(blob())
    subprocess.run(command, check=True, capture_output=True, timeout=30)
    assert (out / "cores/pcsx-rearmed-pico.blob").read_bytes() == core.read_bytes()
    assert (out / "roms/ps1").is_dir() and (out / "saves/ps1/README.txt").is_file()
    assert not list((out / "roms/ps1").iterdir())
    assert not list((out / "saves/ps1").glob("*.MCD"))
    text = (out / "saves/ps1/README.txt").read_text()
    assert "temporary" in text and "discard" in text and "EXE/ISO/CUE" in text
    assert "SUSPEND.PS1" in text and "hold B" in text and "never creates cards" in text
    assert "never writes manual slots" in text and "EXE launches have no snapshots" in text
    if len(sys.argv) > 1:
        delivered = list((out / "cores").glob("*.blob"))
        assert len(delivered) == 1
        for bits in (16, 32):
            image = w / f"package-fat{bits}.img"
            subprocess.run([sys.executable, str(root / "cores/geolith-pico/frontend_fixture.py"),
                            str(image), str(bits)], check=True, timeout=30)
            subprocess.run([sys.argv[1], str(image), str(delivered[0])], check=True, timeout=30)

print("PS1 SD ABI, exact bytes, failure preservation and empty media/card template passed")
