#!/usr/bin/env python3
"""Bind raw Mode-1/2 FIFO geometry and bound the pinned controller's DMA3."""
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
# The fixed desktop data offset assumes an XA subheader. Raw Mode-1 has no
# subheader: retain its header/trailer for 2340-byte mode, skip only four
# bytes after sync for 2048-byte mode, and do not filter arbitrary payload as XA.
patches = [
    ("\t\t\t\tcdr.FifoOffset = 12;\n\t\t\t\tcdr.FifoSize = 2048 + 12;",
     "\t\t\t\tcdr.FifoOffset = cdr.Transfer[3] == 1 ? 4 : 12;\n\t\t\t\tcdr.FifoSize = 2048 + cdr.FifoOffset;"),
    ("\t\tcdr.FifoSize = (cdr.Mode & MODE_SIZE_2340) ? 2340 : 2048 + 12;",
     "\t\tcdr.FifoSize = (cdr.Mode & MODE_SIZE_2340) ? 2340 : 2048 + (cdr.Transfer[3] == 1 ? 4 : 12);"),
    ("\tif ((cdr.Mode & MODE_SF) && (subhdr->mode & 0x44) == 0x44) // according to nocash",
     "\tif ((cdr.Mode & MODE_SF) && buf[3] == 2 && (subhdr->mode & 0x44) == 0x44) // XA subheader only"),
]
for old, new in patches:
    if text.count(old) != 1:
        raise SystemExit("CD Mode-1 FIFO/filter adaptation anchor changed")
    text = text.replace(old, new)
# Use checked gap lengths rather than the desktop backend's assumed 150 frames.
# Track ownership starts at INDEX 00 (or virtual silence); getTD remains INDEX 01.
# The controller's existing negative-relative sub-Q path then counts down to it.
for old, new in [
    ("\t\tif (sect - current >= 150)", "\t\tif (current < sect - pcsx_pico_cd_pregap(cdr.CurTrack + 1))"),
    ("\t\tpregap = 150;", "\t\tpregap = pcsx_pico_cd_pregap(cdr.CurTrack + 1);"),
    ("\tif (next_s - this_s < pregap && cdr.CurTrack <= cdr.ResultTN[1])",
     "\tif (next_s - this_s <= pregap && cdr.CurTrack <= cdr.ResultTN[1])"),
]:
    if text.count(old) != 1:
        raise SystemExit("CD normalized TOC/sub-Q adaptation anchor changed")
    text = text.replace(old, new)
out.write_text("/* Native adaptation; see prepare_cdrom.py and upstream.json. */\n"
               "extern int pcsx_pico_cd_pregap(int track);\n" + text)
print("Pinned CD controller retained; Mode-1 FIFO, bounded DMA and checked TOC/pregap/sub-Q enforced")
