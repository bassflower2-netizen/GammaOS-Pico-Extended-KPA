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
# Extra clocks before the final read must not leave the serial cursor outside
# its actual response (or overrun buf after an unfinished memory-card read).
guard = """\t\t\tif (parp >= bufcount || parp >= sizeof(buf) - 1) {
\t\t\t\tpadst = mcdst = rdwr = 0; parp = bufcount = 0; buf[0] = 0xff;
\t\t\t\treturn;
\t\t\t}
"""
replace("\t\tcase 2:\n\t\t\tif (parp < 255)", "\t\tcase 2:\n" + guard + "\t\t\tif (parp < 255)")
replace("\t\tcase 5:\n\t\t\tparp++;", "\t\tcase 5:\n" + guard + "\t\t\tparp++;")
replace("\t\t\tif (rdwr) { parp++; return; }",
        "\t\t\tif (rdwr) {\n" + guard + "\t\t\t\tparp++; return;\n\t\t\t}")
# This pinned engine schedules every byte with one fixed delay. Baud/mode
# registers are retained as guest state, but do not determine its event clock.
if text.count("set_event(PSXINT_SIO, SIO_CYCLES);") != 9:
    raise SystemExit("SIO byte-clock scheduler anchors changed")
layout = """
#define PCSX_NATIVE_SIO_TAG 0x314f4953u
typedef struct {
	u32 tag;
	u8 buf[256];
	u16 stat, mode, ctrl, baud;
	u32 bufcount, parp, mcdst, rdwr, padst;
	u8 adrH, adrL;
	u16 reserved;
} PcsxNativeSioState;
typedef char sio_state_size[(sizeof(PcsxNativeSioState) == 292) ? 1 : -1];
"""
codec = r"""
size_t pcsx_backend_sio_state_bytes(void) { return sizeof(PcsxNativeSioState); }
int pcsx_backend_sio_state_check(const void *buffer, size_t bytes, unsigned enabled)
{
	PcsxNativeSioState s;
	if (!buffer || bytes != sizeof(s) || enabled > 3) return -1;
	memcpy(&s, buffer, sizeof(s));
	if (s.tag != PCSX_NATIVE_SIO_TAG || s.reserved ||
		(s.stat & ~0x207u) || (s.stat & 5u) != 5u || (s.mode & ~0x013fu) ||
		(s.ctrl & ~0x3f2fu) || s.bufcount >= sizeof(s.buf) || s.parp > s.bufcount ||
		s.mcdst > 5 || s.rdwr > 2 || s.padst > 2 || (s.mcdst && s.padst)) return -1;
	if ((s.mcdst || s.padst) && !(s.ctrl & CTRL_SEL)) return -1;
	if (s.mcdst && !(enabled & (1u << ((s.ctrl >> 13) & 1)))) return -1;
	if (s.mcdst >= 2 && !s.rdwr) return -1;
	if (s.mcdst >= 4 && ((s.adrH << 8) | s.adrL) >= MCD_SIZE / 128) return -1;
	if (s.mcdst == 1 && (s.bufcount != 3 || (!s.rdwr && s.parp))) return -1;
	if (s.mcdst == 2 && (s.bufcount != 3 || s.parp != 3)) return -1;
	if ((s.mcdst == 3 || s.mcdst == 4) && (s.bufcount != 1 || s.parp)) return -1;
	if (s.mcdst == 5 && s.bufcount != (s.rdwr == 1 ? 133u : 131u)) return -1;
	if (s.mcdst == 5 && s.rdwr == 2 &&
		(s.buf[129] != 0x5c || s.buf[130] != 0x5d ||
		 (s.buf[131] != 0x47 && s.buf[131] != 0x4e) ||
		 (s.parp < 128 && s.buf[131] != 0x47))) return -1;
	if (s.padst == 1 && (s.bufcount != 1 || s.parp)) return -1;
	if (s.padst == 2 && (!s.parp || s.bufcount > 8)) return -1;
	return 0;
}
int pcsx_backend_sio_event_check(u32 pending, u32 sio_cycles)
{
	/* IRQ consumption does not finish the serial request. Guest ACK can
	 * independently clear either SIO status or I_STAT; no latch equivalence
	 * or synthetic event reconstruction belongs in a saved-state inspector. */
	return (pending & (1u << PSXINT_SIO)) && sio_cycles != SIO_CYCLES ? -1 : 0;
}
int pcsx_backend_sio_state_hw_check(const void *buffer, size_t bytes, const void *hw, size_t hw_bytes)
{
	PcsxNativeSioState s;
	const u8 *p = hw;
	if (!buffer || bytes != sizeof(s) || !hw || hw_bytes != 0x10000) return -1;
	memcpy(&s, buffer, sizeof(s));
	/* The same comparison serves saved HW preflight and current HW binding.
	 * Read bytes explicitly so native records/HW need not be aligned. */
#define SIO_HW16(at) (p[at] | (u16)p[(at) + 1] << 8)
	return s.stat != SIO_HW16(0x1044) || s.mode != SIO_HW16(0x1048) ||
		s.ctrl != SIO_HW16(0x104a) || s.baud != SIO_HW16(0x104e) ? -1 : 0;
#undef SIO_HW16
}
int pcsx_backend_sio_state_compatible(const void *buffer, size_t bytes)
{
	return pcsx_backend_sio_state_hw_check(buffer, bytes, psxRegs.ptrs.psxH, 0x10000);
}
int pcsx_backend_sio_capture(void *token, unsigned enabled)
{
	PcsxNativeSioState s;
	memset(&s, 0, sizeof(s)); s.tag = PCSX_NATIVE_SIO_TAG;
	memcpy(s.buf, buf, sizeof(buf));
	s.stat = SWAPu16(StatReg); s.mode = SWAPu16(ModeReg);
	s.ctrl = SWAPu16(CtrlReg); s.baud = SWAPu16(BaudReg);
	s.bufcount = bufcount; s.parp = parp; s.mcdst = mcdst; s.rdwr = rdwr; s.padst = padst;
	s.adrH = adrH; s.adrL = adrL;
	if (pcsx_backend_sio_state_check(&s, sizeof(s), enabled)) return -1;
	return SaveFuncs.write(token, &s, sizeof(s)) == sizeof(s) ? 0 : -1;
}
int pcsx_backend_sio_state_restore(const void *buffer, size_t bytes, unsigned enabled)
{
	PcsxNativeSioState s;
	if (pcsx_backend_sio_state_check(buffer, bytes, enabled) ||
		pcsx_backend_sio_state_compatible(buffer, bytes)) return -1;
	memcpy(&s, buffer, sizeof(s)); memcpy(buf, s.buf, sizeof(buf));
	bufcount = s.bufcount; parp = s.parp; mcdst = s.mcdst; rdwr = s.rdwr; padst = s.padst;
	adrH = s.adrH; adrL = s.adrL;
	return 0; /* CPU/HW/event deadlines belong to the machine coordinator. */
}
int pcsx_backend_sio_overlaps(const void *ptr, size_t bytes)
{
	uintptr_t x = (uintptr_t)ptr;
#define SIO_OVERLAP(v) do { uintptr_t y = (uintptr_t)&(v); \
	if (bytes && (x <= y ? y - x < bytes : x - y < sizeof(v))) return 1; } while (0)
	SIO_OVERLAP(buf); SIO_OVERLAP(bufcount); SIO_OVERLAP(parp); SIO_OVERLAP(mcdst);
	SIO_OVERLAP(rdwr); SIO_OVERLAP(padst); SIO_OVERLAP(adrH); SIO_OVERLAP(adrL);
#undef SIO_OVERLAP
	return 0;
}
"""
out.with_name("sio_state_layout.h").write_text(
    "/* Generated from the pinned SIO engine; native same-build layout. */\n"
    "#include \"psxcommon.h\"\n" + layout)
out.write_text("/* PS1 native adaptation; see prepare_sio.py and upstream.json. */\n"
               + text + "\n#include <stdint.h>\n" + layout + codec)
print("Pinned SIO serial/IRQ transport: typed write replies and saved-CPU byte clocks, card checksum/reset")
