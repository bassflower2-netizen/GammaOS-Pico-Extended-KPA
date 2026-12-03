#!/usr/bin/env python3
"""Expose the pinned interpreter's actual instruction cache without replacing it."""
import hashlib
import json
from pathlib import Path
import sys

src, out = map(Path, sys.argv[1:])
text = src.read_text()
manifest = json.loads(Path(__file__).with_name("upstream.json").read_text())
if hashlib.sha256((text.rstrip() + "\n").encode()).hexdigest() != manifest["files"]["libpcsxcore/psxinterpreter.c"]:
    raise SystemExit("Refusing to adapt an unpinned interpreter")
anchor = "static struct cache_entry {\n\tu32 tag;\n\tu32 data[4];\n} ICache[256];"
if text.count(anchor) != 1:
    raise SystemExit("Interpreter cache layout anchor changed")
text += '''
/* Internal native participants. The frontend guards ownership and validates
 * the complete cache before restoring. No fetch/execute logic is replaced. */
#include "pcsx_cache.h"
typedef char native_cache_size_matches[(sizeof(ICache) == PCSX_CACHE_BYTES) ? 1 : -1];
int pcsx_backend_cache_capture(void *token)
{
    return SaveFuncs.write(token, ICache, sizeof(ICache)) == (int)sizeof(ICache) ? 0 : -1;
}
int pcsx_backend_cache_restore(const void *buffer)
{
    if (psxCpu != &psxInt || psxRegs.ptrs.intFetch !=
        (Config.icache_emulation ? fetchICache : fetchNoCache)) return -1;
    memcpy(ICache, buffer, sizeof(ICache));
    return 0;
}
'''
out.write_text("/* Native cache access; pinned interpreter retained, see prepare_interpreter.py. */\n" + text)
print("Pinned interpreter fetch/execute retained; native cache capture and checked-mode restore exposed")
