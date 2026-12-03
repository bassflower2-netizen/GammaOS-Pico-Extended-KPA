#!/usr/bin/env python3
"""Keep the pinned CPU's actual LUT/MMIO code behind owned native memory."""
import hashlib
import json
from pathlib import Path
import sys

src, out = map(Path, sys.argv[1:])
text = src.read_text()
manifest = json.loads(Path(__file__).with_name("upstream.json").read_text())
if hashlib.sha256((text.rstrip() + "\n").encode()).hexdigest() != manifest["files"]["libpcsxcore/psxmem.c"]:
    raise SystemExit("Refusing to adapt an unpinned CPU memory unit")
start = "static void * psxMapDefault("
end = "/*  Playstation Memory Map"
reset = "void psxMemReset() {"
shutdown = "void psxMemShutdown() {"
for anchor in [start, end, reset, shutdown]:
    if text.count(anchor) != 1:
        raise SystemExit("CPU memory mapper/reset adaptation anchor changed")
# Replace the desktop mapping implementation, not the actual emulated bus/LUTs.
text = text[:text.index(start)] + text[text.index(end):]
text = text[:text.index(reset)] + """void psxMemReset() {
    /* Native HLE only: no desktop path/stdio BIOS discovery. */
    memset(psxRegs.ptrs.psxP, 0xff, 0x10000);
    if (!DISABLE_MEM_LUTS) mapRam(1);
    Config.HLE = TRUE;
    memset(psxRegs.ptrs.psxR, 0, 0x80000);
}

""" + text[text.index(shutdown):]
for old, new in [
    ("ptr = psxMap(0x80000000, 0x00210000, 1, MAP_TAG_RAM);", "ptr = psxMap(0, 0x00210000, 0, MAP_TAG_RAM);"),
    ("memRLUT = malloc(table_size * sizeof(memRLUT[0]) * 2);", "memRLUT = psxMap(0, table_size * sizeof(memRLUT[0]) * 2, 0, MAP_TAG_LUTS);"),
    ("if (memRLUT == NULL)", "if (memRLUT == MAP_FAILED)"),
    ("free(psxRegs.ptrs.memRLUT);", "if (psxRegs.ptrs.memRLUT) psxUnmap(psxRegs.ptrs.memRLUT, (1ul << (32 - PSXM_SHIFT)) * sizeof(uintptr_t) * 2, MAP_TAG_LUTS);"),
]:
    if text.count(old) != 1:
        raise SystemExit("CPU memory arena allocation adaptation anchor changed")
    text = text.replace(old, new)
out.write_text("/* Native adaptation; see prepare_memory.py and upstream.json. */\n"
               "#define psxMemInit pcsx_backend_mem_init\n"
               "#define psxMemShutdown pcsx_backend_mem_shutdown\n"
               "#define psxMemReset pcsx_backend_mem_reset\n" + text)
print("Pinned CPU LUT/mirror/MMIO retained; exact owned RAM/PIO/HW/ROM/LUT map and HLE-only reset enforced")
