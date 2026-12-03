#!/usr/bin/env python3
"""Expose the pinned interpreter cache and inspect actual native CPU bindings."""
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
/* A saved Config is meaningful only if its real native dispatch is applied.
 * Observe the pinned private tables; do not reconfigure or execute anything. */
int pcsx_backend_cpu_bound(void)
{
    u32 sr = psxRegs.CP0.n.SR;
    int precise = Config.PreciseExceptions, stalls = !Config.DisableStalls;
    return psxCpu == &psxInt && psxRegs.ptrs.psxM && psxRegs.ptrs.psxP &&
        psxRegs.ptrs.psxH && psxRegs.ptrs.psxR && psxRegs.ptrs.memRLUT && psxRegs.ptrs.memWLUT &&
        psxRegs.ptrs.intFetch == (Config.icache_emulation ? fetchICache : fetchNoCache) &&
        psxInt.Execute == (precise ? intExecuteBp : intExecute) &&
        psxInt.ExecuteBlock == (precise ? intExecuteBlockBp : intExecuteBlock) &&
        psxBSC[17] == ((sr & (1u << 29)) ? psxCOP1 : psxCOPd) &&
        psxBSC[18] == ((sr & (1u << 30)) ? (stalls ? psxCOP2_stall : psxCOP2) : psxCOPd) &&
        psxBSC[19] == ((sr & (1u << 31)) ? psxCOP3 : psxCOPd) &&
        psxBSC[0x23] == (precise ? psxLWe : psxLW) &&
        psxBSC[0x2b] == (precise ? psxSWe : psxSW) &&
        psxSPC[0x08] == (precise ? psxJRe : psxJR) &&
        psxSPC[0x09] == (precise ? psxJALRe : psxJALR) &&
        psxSPC[16] == (stalls ? psxMFHI_stall : psxMFHI) &&
        psxSPC[18] == (stalls ? psxMFLO_stall : psxMFLO) &&
        psxSPC[24] == (stalls ? psxMULT_stall : psxMULT) &&
        psxSPC[25] == (stalls ? psxMULTU_stall : psxMULTU) &&
        psxSPC[26] == (stalls ? psxDIV_stall : psxDIV) &&
        psxSPC[27] == (stalls ? psxDIVU_stall : psxDIVU);
}
'''
out.write_text("/* Native cache access; pinned interpreter retained, see prepare_interpreter.py. */\n" + text)
print("Pinned interpreter fetch/execute retained; cache continuation and native CPU binding inspection exposed")
