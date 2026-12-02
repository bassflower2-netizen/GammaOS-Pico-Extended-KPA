#!/usr/bin/env python3
"""Adapt the pinned SIO transport, preserving its serial/IRQ implementation."""
import hashlib
import json
from pathlib import Path
import sys

src, out = map(Path, sys.argv[1:])
text = src.read_text()
manifest = json.loads(Path(__file__).with_name("upstream.json").read_text())
expected = manifest["files"]["libpcsxcore/sio.c"]
if hashlib.sha256((text.rstrip() + "\n").encode()).hexdigest() != expected:
    raise SystemExit("Refusing to adapt an unpinned SIO implementation")


def replace(old, new):
    global text
    if text.count(old) != 1:
        raise SystemExit(f"SIO adaptation anchor changed: {old[:80]!r}")
    text = text.replace(old, new)


def exclude(first, after):
    global text
    if text.count(first) != 1 or text.count(after) != 1:
        raise SystemExit("SIO desktop-provider boundary changed")
    start, end = text.index(first), text.index(after)
    if end <= start:
        raise SystemExit("SIO provider order changed")
    text = text[:start] + "/* Desktop card I/O/UI excluded: pcsx_io.c supplies raw-card services. */\n" + text[end:]


exclude("/**\n * Retrieves memory card size", "// Status Flags")
exclude("void LoadMcd(int mcd, char *str)", "void sioReset()")
# A 16-bit guest address must never index beyond either 128 KiB card.
replace("\t\t\tadrL = value;", """\t\t\tadrL = value;
\t\t\tif ((adrL | (adrH << 8)) >= MCD_SIZE / 128) {
\t\t\t\tmcdst = rdwr = 0; parp = bufcount = 0; buf[0] = 0xff;
\t\t\t\treturn;
\t\t\t}""")
# Reject bad write checksums before touching the card or publishing a save.
replace("\t\t\tif (rdwr == 2) {\n\t\t\t\tif (parp < 128) buf[parp + 1] = value;\n\t\t\t}", """\t\t\tif (rdwr == 2) {
\t\t\t\tif (parp < 128) buf[parp + 1] = value;
\t\t\t\tif (parp == 128) {
\t\t\t\t\tunsigned i; u8 check = adrH ^ adrL;
\t\t\t\t\tfor (i = 1; i <= 128; i++) check ^= buf[i];
\t\t\t\t\tif (check != value) buf[131] = 0x4e;
\t\t\t\t}
\t\t\t}""")
replace("(rdwr == 2 && parp == 129)", "(rdwr == 2 && parp == 129 && buf[131] == 0x47)")
replace("if (rdwr == 2) {\n\t\t\t\t\tswitch", "if (rdwr == 2 && buf[131] == 0x47) {\n\t\t\t\t\tswitch")
replace("void sioReset() {", """void sioReset() {
\tsioWriteCtrl16(CTRL_RESET);
\tmemset(buf, 0, sizeof(buf));
\tbufcount = parp = mcdst = rdwr = padst = 0;
\tadrH = adrL = 0;
\tModeReg = BaudReg = 0;""")
out.write_text("/* PS1 native adaptation; see prepare_sio.py and upstream.json. */\n" + text)
print("Pinned SIO serial/IRQ transport adapted; desktop I/O excluded, card bounds/checksum/reset enforced")
