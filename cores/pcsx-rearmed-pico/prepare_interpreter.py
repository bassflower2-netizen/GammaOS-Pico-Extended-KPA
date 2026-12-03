#!/usr/bin/env python3
"""Expose the pinned interpreter cache and checked native CPU continuation."""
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
    return psxCpu == &psxInt && psxInt.Notify == intNotify && psxInt.ApplyConfig == intApplyConfig &&
        psxRegs.ptrs.psxM && psxRegs.ptrs.psxP &&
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
int pcsx_backend_cpu_overlaps(const void *ptr, size_t bytes)
{
    const void *regions[] = {ICache, psxBSC, psxSPC, &psxInt, &psxCpu};
    const size_t sizes[] = {sizeof(ICache), sizeof(psxBSC), sizeof(psxSPC), sizeof(psxInt), sizeof(psxCpu)};
    uintptr_t x = (uintptr_t)ptr;
    for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        uintptr_t y = (uintptr_t)regions[i];
        if (bytes && (x <= y ? y - x < bytes : x - y < sizes[i])) return 1;
    }
    return 0;
}
int pcsx_backend_cpu_restore(const void *prefix, const void *config, const void *cache)
{
    /* Reject damaged live fixed bindings before ApplyConfig can assert or
     * psxMemOnIsolate can dispatch a notification through a foreign pointer. */
    if (psxCpu != &psxInt || psxInt.Notify != intNotify || psxInt.ApplyConfig != intApplyConfig ||
        (psxSPC[16] != psxMFHI && psxSPC[16] != psxMFHI_stall) ||
        (psxSPC[18] != psxMFLO && psxSPC[18] != psxMFLO_stall) ||
        (psxSPC[24] != psxMULT && psxSPC[24] != psxMULT_stall) ||
        (psxSPC[25] != psxMULTU && psxSPC[25] != psxMULTU_stall) ||
        (psxSPC[26] != psxDIV && psxSPC[26] != psxDIV_stall) ||
        (psxSPC[27] != psxDIVU && psxSPC[27] != psxDIVU_stall)) return -1;
    memcpy(&Config, config, sizeof(Config));
    memcpy(&psxRegs, prefix, offsetof(psxRegisters, ptrs));
    intApplyConfig();
    intNotify(R3000ACPU_NOTIFY_AFTER_LOAD_STATE, NULL);
    psxMemOnIsolate((psxRegs.CP0.n.SR >> 16) & 1);
    /* Notifications clear delay selectors/subcycles and may invalidate cache.
     * Restore the exact validated prefix and cache only after all of them. */
    memcpy(&psxRegs, prefix, offsetof(psxRegisters, ptrs));
    memcpy(ICache, cache, sizeof(ICache));
    return 0;
}
'''
out.write_text("/* Native cache access; pinned interpreter retained, see prepare_interpreter.py. */\n" + text)
print("Pinned interpreter retained; checked CPU/cache continuation and private binding protection exposed")
