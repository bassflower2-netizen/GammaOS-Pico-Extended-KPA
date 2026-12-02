#!/usr/bin/env python3
"""Bound the pinned CD controller's DMA3 fill as well as its sector copy."""
import hashlib
import json
from pathlib import Path
import sys

src, out = map(Path, sys.argv[1:])
text = src.read_text()
manifest = json.loads(Path(__file__).with_name("upstream.json").read_text())
if hashlib.sha256((text.rstrip() + "\n").encode()).hexdigest() != manifest["files"]["libpcsxcore/cdrom.c"]:
    raise SystemExit("Refusing to adapt an unpinned CD controller")
old = "\t\t\tcdsize = (((bcr - 1) & 0xffff) + 1) * 4;"
if text.count(old) != 1:
    raise SystemExit("CD DMA3 adaptation anchor changed")
text = text.replace(old, old + """
\t\t\t/* Bound the complete copy AND filler before touching RAM. */
\t\t\tif (cdsize > max_words * 4) {
\t\t\t\tHW_DMA3_CHCR &= SWAPu32(~0x11000000u);
\t\t\t\tpsxRegs.interrupt &= ~(1u << PSXINT_CDRDMA);
\t\t\t\tDMA_INTERRUPT(3);
\t\t\t\treturn;
\t\t\t}
""")
out.write_text("/* Native adaptation; see prepare_cdrom.py and upstream.json. */\n" + text)
print("Pinned CD controller command/FIFO/IRQ/DMA3 retained; copy and filler RAM bounds enforced")
