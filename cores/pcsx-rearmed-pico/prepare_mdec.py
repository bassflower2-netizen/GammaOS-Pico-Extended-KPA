#!/usr/bin/env python3
"""Keep the pinned MDEC transform/DMA engine, bound its native RAM accesses."""
import hashlib
import json
from pathlib import Path
import sys

src, out = map(Path, sys.argv[1:])
text = src.read_text()
manifest = json.loads(Path(__file__).with_name("upstream.json").read_text())
if hashlib.sha256((text.rstrip() + "\n").encode()).hexdigest() != manifest["files"]["libpcsxcore/mdec.c"]:
    raise SystemExit("Refusing to adapt an unpinned MDEC implementation")


def replace(old, new, count=1):
    global text
    if text.count(old) != count:
        raise SystemExit(f"MDEC adaptation anchor changed: {old[:80]!r}")
    text = text.replace(old, new)


replace("static int iq_y[DSIZE2], iq_uv[DSIZE2];", """static int iq_y[DSIZE2], iq_uv[DSIZE2];

/* No host allocation or callbacks. Invalid DMA must not leave a stale worker
 * event, partial image or pending output request attached to an old stream. */
static void native_mdec_abort(void)
{
\tmdec.reg1 = 0;
\tmdec.rl = mdec.rl_end = (u16 *)(psxRegs.ptrs.psxM + 0x100000);
\tmdec.block_buffer_pos = NULL;
\tmemset(&mdec.pending_dma1, 0, sizeof(mdec.pending_dma1));
\tpsxRegs.interrupt &= ~((1u << PSXINT_MDECINDMA) | (1u << PSXINT_MDECOUTDMA));
\tHW_DMA0_CHCR &= SWAP32(~0x01000000u);
\tHW_DMA1_CHCR &= SWAP32(~0x01000000u);
\tpsxHwWriteDmaIcr32((psxHu32(0x10f4) & 0x00ffffffu) | (3u << 24));
\tschedule_timeslice(&psxRegs);
}

/* Preflight complete macroblocks before any destination write. The original
 * rl2blk also checks each read, and source/output spans must not overlap. */
static int native_mdec_input_ok(unsigned bytes, unsigned block_bytes, const u8 *dst)
{
\tconst u16 *p = mdec.rl;
\tuintptr_t lo = (uintptr_t)psxRegs.ptrs.psxM, end = lo + 0x200000;
\tuintptr_t r = (uintptr_t)p, re = (uintptr_t)mdec.rl_end, d = (uintptr_t)dst;
\tunsigned buffered = 0, blocks, i, j;
\tif (r < lo || re < r || re > end || ((r | re) & 1)) return 0;
\tif (r < re && d < re && r < d + bytes) return 0;
\tif (mdec.block_buffer_pos) {
\t\tuintptr_t b = (uintptr_t)mdec.block_buffer_pos, base = (uintptr_t)mdec.block_buffer;
\t\tif (b < base || b - base >= block_bytes || ((b - base) & 3)) return 0;
\t\tbuffered = block_bytes - (unsigned)(b - base);
\t}
\tif (bytes <= buffered) return 1;
\tblocks = (bytes - buffered + block_bytes - 1) / block_bytes;
\tfor (i = 0; i < blocks; i++) for (j = 0; j < 6; j++) {
\t\tunsigned k = 0;
\t\tif (p >= mdec.rl_end) return 0;
\t\tp++; /* DC */
\t\tfor (;;) {
\t\t\tunsigned code;
\t\t\tif (p >= mdec.rl_end) return 0;
\t\t\tcode = SWAP16(*p++);
\t\t\tif (code == 0xfe00) break;
\t\t\tk += (code >> 10) + 1;
\t\t\tif (k > 63) break;
\t\t}
\t}
\treturn 1;
}""")
replace("\n\t\trl = SWAP16(*mdec_rl); mdec_rl++;", "\n\t\tif (mdec_rl >= mdec.rl_end) return NULL;\n\t\trl = SWAP16(*mdec_rl); mdec_rl++;")
replace("\n\t\t\trl = SWAP16(*mdec_rl); mdec_rl++;", "\n\t\t\tif (mdec_rl >= mdec.rl_end) return NULL;\n\t\t\trl = SWAP16(*mdec_rl); mdec_rl++;")
replace("\tmdec.rl = (u16 *)&psxRegs.ptrs.psxM[0x100000];", "\tnative_mdec_abort();")
replace("\t\tmdec.pending_dma1.adr = 0;\n\t\tmdec.block_buffer_pos = 0;", "\t\tnative_mdec_abort();")
replace("\tint size;\n\n\tif (chcr != 0x01000201)", "\tu32 words;\n\tint size;\n\n\tif (chcr != 0x01000201)")
replace('log_unhandled("mdec0: invalid dma %08x\\n", chcr);\n\t\treturn;', 'log_unhandled("mdec0: invalid dma %08x\\n", chcr);\n\t\tnative_mdec_abort(); return;')
replace("\tsize = (bcr >> 16) * (bcr & 0xffff);", "\twords = (bcr >> 16) * (bcr & 0xffff);")
replace("if (mem == INVALID_PTR || size > words_max)", "if (mem == INVALID_PTR || !words || words > words_max)")
replace("\t\tHW_DMA0_CHCR &= SWAP32(~0x01000000);\n\t\treturn;", "\t\tnative_mdec_abort(); return;")
replace("\tswitch (cmd >> 28) {", "\tsize = (int)words; /* bounded to mapped RAM before converting */\n\tswitch (cmd >> 28) {")
replace("if(mdec.pending_dma1.adr)", "if(mdec.pending_dma1.chcr)")
replace("\t\t\tmdec.pending_dma1.adr = 0;", "\t\t\tmemset(&mdec.pending_dma1, 0, sizeof(mdec.pending_dma1));")
replace("\t\t\t\tconst u8 *p = mem;", "\t\t\t\tconst u8 *p = mem;\n\t\t\t\t/* This pinned engine uploads both 64-byte quantization tables. */\n\t\t\t\tif (size < 32) { native_mdec_abort(); return; }")
replace('log_unhandled("mdec: unknown command %08x\\n", cmd);\n\t\t\tbreak;', 'log_unhandled("mdec: unknown command %08x\\n", cmd);\n\t\t\tnative_mdec_abort(); return;')
replace('log_unhandled("mdec1: invalid dma %08x\\n", chcr);\n\t\treturn;', 'log_unhandled("mdec1: invalid dma %08x\\n", chcr);\n\t\tnative_mdec_abort(); return;')
first = text.index("\t/* size in byte */", text.index("void psxDma1("))
last = text.index("\n\tif (mdec.reg0 & MDEC0_RGB24)", first)
old = text[first:last]
replace(old, """\tadr &= ~3;
\timage = getDmaRam(adr, &words_max);
\tif (image == INVALID_PTR || !words || words > words_max) {
\t\tnative_mdec_abort(); return;
\t}
\tsize = (int)(words * 4); /* at most the mapped 2 MiB RAM window */
\tif (!(mdec.reg1 & MDEC1_BUSY)) {
\t\tmdec.pending_dma1.adr = adr;
\t\tmdec.pending_dma1.bcr = bcr;
\t\tmdec.pending_dma1.chcr = chcr; /* address zero is a valid pending DMA */
\t\treturn;
\t}
\tif (!native_mdec_input_ok((unsigned)size,
\t\t(mdec.reg0 & MDEC0_RGB24) ? SIZE_OF_16B_BLOCK : SIZE_OF_24B_BLOCK, image)) {
\t\tnative_mdec_abort(); return;
\t}""")
for block in ["SIZE_OF_16B_BLOCK", "SIZE_OF_24B_BLOCK"]:
    old = f"""\t\t\tint n = mdec.block_buffer - mdec.block_buffer_pos + {block};
\t\t\t/* TODO: check if partial block do not  larger than size */
\t\t\tmemcpy(image, mdec.block_buffer_pos, n);
\t\t\timage += n;
\t\t\tsize -= n;
\t\t\tmdec.block_buffer_pos = 0;"""
    replace(old, f"""\t\t\tint n = mdec.block_buffer - mdec.block_buffer_pos + {block};
\t\t\tif (n > size) n = size;
\t\t\tmemcpy(image, mdec.block_buffer_pos, n);
\t\t\timage += n; size -= n; mdec.block_buffer_pos += n;
\t\t\tif (mdec.block_buffer_pos == mdec.block_buffer + {block})
\t\t\t\tmdec.block_buffer_pos = NULL;""")
replace("\t\t\tmdec.rl = rl2blk(blk, mdec.rl);", "\t\t\tmdec.rl = rl2blk(blk, mdec.rl);\n\t\t\tif (!mdec.rl) { native_mdec_abort(); return; }", count=4)
replace("\t/* define the power of mdec */", "\tpsxCpu->Clear(adr, words); /* retain the core's DMA code-cache hook */\n\t/* define the power of mdec */")
replace("if (mdec.rl >= mdec.rl_end || SWAP16(*(mdec.rl)) == MDEC_END_OF_DATA)", "if (!mdec.block_buffer_pos &&\n\t    (mdec.rl >= mdec.rl_end || SWAP16(*(mdec.rl)) == MDEC_END_OF_DATA))")
# Keep the context check tied to the real scheduler formulas, not an assumed
# byte rate. Input table DMA uses words; output includes the native fixed delay.
for anchor in ["set_event(PSXINT_MDECINDMA, size);",
               "set_event(PSXINT_MDECOUTDMA, words * MDEC_BIAS + MDEC_DELAY);"]:
    replace(anchor, anchor)
# Save must not change pointers. Preserve a legal one-past-RAM stream end and
# the exact partial-output cursor on a trusted round-trip of this backend.
replace("\tmdec.rl = (u16 *)(base + (v & 0x1ffffe));", """\tif (Mode == 0) {
\t\tif (v > 0x200000 || (v & 1)) { mdecInit(); return -1; }
\t\tmdec.rl = (u16 *)(base + v);
\t}""")
replace("\tmdec.rl_end = (u16 *)(base + (v & 0x1ffffe));", """\tif (Mode == 0) {
\t\tif (v > 0x200000 || (v & 1) || base + v < (u8 *)mdec.rl) { mdecInit(); return -1; }
\t\tmdec.rl_end = (u16 *)(base + v);
\t}""")
replace("\tmdec.block_buffer_pos = 0;\n\tif (v && v < sizeof(mdec.block_buffer))\n\t\tmdec.block_buffer_pos = mdec.block_buffer;", """\tif (Mode == 0) {
\t\tunsigned block_bytes = (mdec.reg0 & MDEC0_RGB24) ? SIZE_OF_16B_BLOCK : SIZE_OF_24B_BLOCK;
\t\tif (v >= block_bytes || (v & 3)) { mdecInit(); return -1; }
\t\tmdec.block_buffer_pos = v ? mdec.block_buffer + v : NULL;
\t}""")
# A native participant retains the exact private decoder data without loading
# through a partially consumed legacy stream or serializing host pointers.
first = text.index("struct _pending_dma1 {")
last = text.index("};", first) + 2
layout = '''
#define PCSX_NATIVE_MDEC_TAG 0x3143444du /* MDC1, native endian */
typedef struct {
    u32 tag, reg0, reg1, rl, rl_end, block_pos;
    u8 block_buffer[16*16*3];
    struct _pending_dma1 pending;
    s32 quant_y[64], quant_uv[64];
} PcsxNativeMdecState;
'''
out.with_name("mdec_state_layout.h").write_text(
    '#ifndef PICO_MDEC_STATE_LAYOUT_H\n#define PICO_MDEC_STATE_LAYOUT_H\n'
    '#include "psxcommon.h"\n' + text[first:last] + layout + '\n#endif\n')
text += '\n#include <stddef.h>\n' + layout + '''
typedef char native_mdec_state_fixed[(sizeof(PcsxNativeMdecState) == 1316 &&
    sizeof(iq_y) == sizeof(((PcsxNativeMdecState *)0)->quant_y)) ? 1 : -1];
size_t pcsx_backend_mdec_state_bytes(void) { return sizeof(PcsxNativeMdecState); }
/* Pure inspection. Quantization values must come from the actual byte upload
 * and pinned prescale lattice; no live RAM, events or decoder state is read. */
int pcsx_backend_mdec_state_check(const void *buffer, size_t bytes)
{
    PcsxNativeMdecState s;
    u32 words, block_bytes;
    unsigned i;
    if (!buffer || bytes != sizeof(s)) return -1;
    memcpy(&s, buffer, sizeof(s));
    block_bytes = (s.reg0 & MDEC0_RGB24) ? SIZE_OF_16B_BLOCK : SIZE_OF_24B_BLOCK;
    if (s.tag != PCSX_NATIVE_MDEC_TAG || (s.reg1 & ~(MDEC1_BUSY | MDEC1_STP)) ||
        ((s.reg1 & MDEC1_BUSY) && !(s.reg1 & MDEC1_STP)) ||
        s.rl > s.rl_end || s.rl_end > 0x200000u || ((s.rl | s.rl_end) & 1u) ||
        s.block_pos >= block_bytes || (s.block_pos & 3u) ||
        (s.block_pos && !(s.reg1 & MDEC1_BUSY))) return -1;
    if (!s.pending.chcr) {
        if (s.pending.adr || s.pending.bcr) return -1;
    } else {
        words = (s.pending.bcr >> 16) * (s.pending.bcr & 0xffffu);
        if (s.pending.chcr != 0x01000200u || (s.reg1 & MDEC1_BUSY) || s.block_pos ||
            (s.pending.adr & 0x800003u) || !words ||
            words > (0x200000u - (s.pending.adr & 0x1ffffcu)) / 4u) return -1;
    }
    for (i = 0; i < DSIZE2; i++) {
        int step = SCALER(aanscales[zscan[i]], AAN_PRESCALE_SCALE);
        if (s.quant_y[i] < 0 || s.quant_uv[i] < 0 ||
            s.quant_y[i] > 255 * step || s.quant_uv[i] > 255 * step ||
            s.quant_y[i] % step || s.quant_uv[i] % step) return -1;
    }
    return 0;
}
int pcsx_backend_mdec_state_context_check(const void *buffer, size_t bytes,
    u32 pending, u32 input_cycles, u32 output_cycles)
{
    u32 status;
    if (!buffer || bytes != sizeof(PcsxNativeMdecState)) return -1;
    memcpy(&status, (const u8 *)buffer + offsetof(PcsxNativeMdecState, reg1), sizeof(status));
    if ((pending & (1u << PSXINT_MDECINDMA)) &&
        (!input_cycles || input_cycles > 0x200000u / 4u)) return -1;
    if ((pending & (1u << PSXINT_MDECOUTDMA)) &&
        (!(status & MDEC1_BUSY) || output_cycles <= MDEC_DELAY ||
         output_cycles > MDEC_DELAY + (0x200000u / 4u) * MDEC_BIAS ||
         (output_cycles - MDEC_DELAY) % MDEC_BIAS)) return -1;
    /* A deferred request has no output event until input arrives. A partial
     * block can remain BUSY after completion. Guest CHCR cancellation need not
     * cancel the CPU event, and inactive clocks are inert history. */
    return 0;
}
static int native_mdec_offset(const void *p, uintptr_t base, u32 limit, u32 *offset)
{
    uintptr_t v = (uintptr_t)p;
    if (v < base || v - base > limit) return -1;
    *offset = (u32)(v - base); return 0;
}
int pcsx_backend_mdec_capture(void *token)
{
    PcsxNativeMdecState s = {0};
    uintptr_t base = (uintptr_t)psxRegs.ptrs.psxM;
    if (!base || native_mdec_offset(mdec.rl, base, 0x200000u, &s.rl) ||
        native_mdec_offset(mdec.rl_end, base, 0x200000u, &s.rl_end)) return -1;
    if (mdec.block_buffer_pos &&
        (native_mdec_offset(mdec.block_buffer_pos, (uintptr_t)mdec.block_buffer,
            sizeof(mdec.block_buffer) - 1u, &s.block_pos) || !s.block_pos)) return -1;
    s.tag = PCSX_NATIVE_MDEC_TAG; s.reg0 = mdec.reg0; s.reg1 = mdec.reg1;
    memcpy(s.block_buffer, mdec.block_buffer, sizeof(s.block_buffer)); s.pending = mdec.pending_dma1;
    memcpy(s.quant_y, iq_y, sizeof(iq_y)); memcpy(s.quant_uv, iq_uv, sizeof(iq_uv));
    if (pcsx_backend_mdec_state_check(&s, sizeof(s))) return -1;
    return SaveFuncs.write(token, &s, sizeof(s)) == (int)sizeof(s) ? 0 : -1;
}
int pcsx_backend_mdec_state_restore(const void *buffer, size_t bytes)
{
    PcsxNativeMdecState s;
    u8 *base = psxRegs.ptrs.psxM;
    if (pcsx_backend_mdec_state_check(buffer, bytes)) return -1;
    memcpy(&s, buffer, sizeof(s));
    mdec.reg0 = s.reg0; mdec.reg1 = s.reg1;
    mdec.rl = (const u16 *)(base + s.rl); mdec.rl_end = (const u16 *)(base + s.rl_end);
    memcpy(mdec.block_buffer, s.block_buffer, sizeof(s.block_buffer));
    mdec.block_buffer_pos = s.block_pos ? mdec.block_buffer + s.block_pos : NULL;
    mdec.pending_dma1 = s.pending;
    memcpy(iq_y, s.quant_y, sizeof(iq_y)); memcpy(iq_uv, s.quant_uv, sizeof(iq_uv));
    return 0;
}
'''
out.write_text("/* Native adaptation; pinned transform retained, see prepare_mdec.py. */\n" + text)
print("Pinned MDEC IDCT/YUV/DMA retained; typed decoder and saved-CPU DMA clocks exposed without host pointers")
