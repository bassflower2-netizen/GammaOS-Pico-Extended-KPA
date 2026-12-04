#!/usr/bin/env python3
"""Bind pinned CPU lifecycle entries to the owned HLE-only machine API."""
import hashlib
import json
from pathlib import Path
import sys

src, out = map(Path, sys.argv[1:])
text = src.read_text()
manifest = json.loads(Path(__file__).with_name("upstream.json").read_text())
if hashlib.sha256((text.rstrip() + "\n").encode()).hexdigest() != manifest["files"]["libpcsxcore/r3000a.c"]:
    raise SystemExit("Refusing to adapt an unpinned CPU lifecycle implementation")


def replace_function(first, after, replacement):
    global text
    if text.count(first) != 1 or text.count(after) != 1:
        raise SystemExit("CPU lifecycle adaptation boundary changed")
    start, end = text.index(first), text.index(after)
    if end <= start:
        raise SystemExit("CPU lifecycle adaptation order changed")
    text = text[:start] + replacement + text[end:]


replace_function("void psxReset() {", "void psxShutdown() {", """/* A no-argument reset cannot provide font scratch, region, owned device
 * arenas or selected media. Cold HLE preparation uses the explicit APIs;
 * legacy reset must stop, never run the desktop/real-BIOS bootstrap. */
void psxReset(void) {
    pcsx_pico_runtime_legacy_stop();
}

""")
replace_function("void psxShutdown() {", "// cp0 is passed separately", """void psxShutdown(void) {
    if (pcsx_pico_machine_close(0)) pcsx_pico_runtime_legacy_stop();
}

""")
out.write_text("/* Native HLE lifecycle adaptation; see prepare_r3000a.py. */\n"
               '#include "pcsx_machine.h"\n#include "pcsx_runtime.h"\n' + text)
print("Pinned CPU exception/GTE/IRQ engine retained; owned close and fail-closed legacy reset bound")
