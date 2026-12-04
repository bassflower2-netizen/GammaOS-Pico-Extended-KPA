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
# A pause backs up by up to four sectors. Borrowing a minute must produce
# second 59; the pinned helper's 60 makes the resumed MSF invalid.
old = "\t\t\tmsfi[1] = 60;"
if text.count(old) != 1:
    raise SystemExit("CD pause MSF borrow adaptation anchor changed")
text = text.replace(old, "\t\t\tmsfi[1] = 59;")
# The machine-state context check below derives DMA3's legal event delay from
# this exact native copy geometry. Do not retain it across an unaudited change.
if text.count("\t\t\tcycles = (cdsize / 4) * 24;") != 1:
    raise SystemExit("CD DMA3 event-clock adaptation anchor changed")
# Extract the exact pointer-free private controller, not an independently
# maintained substitute. The native codec keeps its actual FIFO geometry and
# never invokes legacy cdrFreeze's media reread, volume callback or fixups.
first, last = "static struct {\n", "\n} cdr;"
if text.count(first) != 1 or text.count(last) != 1:
    raise SystemExit("CD private state layout boundary changed")
body = text.split(first, 1)[1].split(last, 1)[0]
layout = """
#define PCSX_NATIVE_CDR_TAG 0x31524443u
typedef struct {
""" + body + """
} PcsxNativeCdController;
typedef struct {
	u32 tag, type, status, nodisk, mode1;
} PcsxNativeCdControllerHeader;
"""
codec = r"""
typedef char cdr_state_layout_size[(sizeof(PcsxNativeCdController) == sizeof(cdr)) ? 1 : -1];
static int native_msf(const u8 *p, int fourth)
{
	return p[0] <= 100 && p[1] < 60 && p[2] < 75 && (!fourth || !p[3]);
}
static int native_cdr_check(const PcsxNativeCdController *s, unsigned sectors, unsigned tracks)
{
	const u8 *xa = (const u8 *)&s->Xa;
	unsigned i, end = sectors + 150u;
	if (!sectors || sectors > 449849u || !tracks || tracks > 99 ||
		s->unused0 || s->unused1 || s->unused2 ||
		(s->freeze_ver != 0 && s->freeze_ver != 0x63647203u) ||
		s->IrqStat > DiskError || s->ParamC > sizeof(s->Param) || s->ParamP > sizeof(s->Param) ||
		s->ResultC > sizeof(s->Result) || s->ResultReady > 1 || s->SetlocPending > 1 ||
		s->Reading > 1 || s->Play > 1 || s->Muted > 1 || (s->Reading && s->Play) ||
		s->TrackChanged > 1 || s->ReportDelay > 60 || s->SubqForwardSectors > SUBQ_FORWARD_SECTORS ||
		s->CurTrack < 1 || (unsigned)s->CurTrack > tracks + 1 ||
		s->FileChannelSelected > 1 || s->FilterFile < 0 || s->FilterFile > 255 ||
		s->FilterChannel < 0 || s->FilterChannel > 255 || s->CmdInProgress > 0x1ff ||
		s->DriveState > DRIVESTATE_SEEK || s->FastForward > 1 || s->FastBackward > 1 ||
		(s->FastForward && s->FastBackward) || s->FifoOffset > DATA_SIZE ||
		(s->FifoSize != 0 && s->FifoSize != 2052 && s->FifoSize != 2060 && s->FifoSize != 2340) ||
		s->ResultTN[0] != 1 || s->ResultTN[1] != tracks || !native_msf(s->ResultTD, 1) ||
		!native_msf(s->SetSectorPlay, 1) || !native_msf(s->SetSector, 1) ||
		s->SetSectorEnd[0] != end / 4500u || s->SetSectorEnd[1] != end / 75u % 60u ||
		s->SetSectorEnd[2] != end % 75u || s->SetSectorEnd[3]) return -1;
	for (i = 2; i < sizeof(s->ResultTN); i++) if (s->ResultTN[i]) return -1;
	if (!(s->Prev[0] == 255 && s->Prev[1] == 255 && s->Prev[2] == 255) &&
		!native_msf(s->Prev, 0)) return -1;
	if (s->Prev[3] != 0 && s->Prev[3] != 255) return -1;
	/* The current FAT provider accepts data/Form-1 only. XA audio sectors
	 * remain unsupported; no unchecked decoder history enters native math. */
	if (s->AdpcmActive) return -1;
	for (i = 0; i < sizeof(s->Xa); i++) if (xa[i]) return -1;
	return 0;
}
size_t pcsx_backend_cd_state_bytes(void)
{
	return sizeof(PcsxNativeCdControllerHeader) + sizeof(cdr);
}
int pcsx_backend_cd_state_check(const void *buffer, size_t bytes, unsigned sectors, unsigned tracks, unsigned mode)
{
	PcsxNativeCdControllerHeader h;
	PcsxNativeCdController s;
	if (!buffer || bytes != pcsx_backend_cd_state_bytes() || (mode != 1 && mode != 2)) return -1;
	memcpy(&h, buffer, sizeof(h)); memcpy(&s, (const u8 *)buffer + sizeof(h), sizeof(s));
	if (h.tag != PCSX_NATIVE_CDR_TAG || h.type != CDRT_DATA || h.status || h.nodisk || h.mode1 != (mode == 1))
		return -1;
	return native_cdr_check(&s, sectors, tracks);
}
int pcsx_backend_cd_state_context_check(const void *buffer, size_t bytes, u32 pending, u32 dma_cycles)
{
	u16 command;
	u8 ctrl, irq;
	const u8 *p = buffer;
	if (!p || bytes != pcsx_backend_cd_state_bytes()) return -1;
	p += sizeof(PcsxNativeCdControllerHeader);
	memcpy(&command, p + offsetof(PcsxNativeCdController, CmdInProgress), sizeof(command));
	memcpy(&ctrl, p + offsetof(PcsxNativeCdController, Ctrl), sizeof(ctrl));
	memcpy(&irq, p + offsetof(PcsxNativeCdController, IrqStat), sizeof(irq));
	/* cdrInterrupt consumes its event when blocked by an outstanding result.
	 * cdrWrite3's acknowledgement then re-arms it. Do not reject that genuine
	 * unscheduled command/second-response phase, or require idle stale stamps
	 * to be zero. A runnable command still needs its own saved CPU event. */
	if ((command || (ctrl & 0x80u)) && !irq && !(pending & (1u << PSXINT_CDR))) return -1;
	/* Every native DMA3 completion comes from 1..65536 copied/filler words,
	 * at 24 cycles per word. Guest cancellation may leave the event pending
	 * after CHCR was cleared; this is deliberately not a CHCR equivalence. */
	if ((pending & (1u << PSXINT_CDRDMA)) &&
		(!dma_cycles || dma_cycles > 0x10000u * 24u || dma_cycles % 24u)) return -1;
	return 0;
}
int pcsx_backend_cd_capture(void *token, unsigned sectors, unsigned tracks, unsigned mode)
{
	PcsxNativeCdControllerHeader h = {PCSX_NATIVE_CDR_TAG, cdr_stat.Type, cdr_stat.Status,
		cdr_stat.nodisk, cdr_stat.mode1};
	/* These are layout-identical pointer-free objects extracted above. Copy
	 * once to aligned local storage to avoid aliasing distinct C struct types. */
	PcsxNativeCdController s;
	memcpy(&s, &cdr, sizeof(s));
	if ((mode != 1 && mode != 2) || h.type != CDRT_DATA || h.status || h.nodisk ||
		h.mode1 != (mode == 1) || native_cdr_check(&s, sectors, tracks)) return -1;
	if (SaveFuncs.write(token, &h, sizeof(h)) != sizeof(h) ||
		SaveFuncs.write(token, &cdr, sizeof(cdr)) != sizeof(cdr)) return -1;
	return 0;
}
int pcsx_backend_cd_state_restore(const void *buffer, size_t bytes, unsigned sectors, unsigned tracks, unsigned mode)
{
	PcsxNativeCdControllerHeader h;
	if (pcsx_backend_cd_state_check(buffer, bytes, sectors, tracks, mode)) return -1;
	memcpy(&h, buffer, sizeof(h));
	memcpy(&cdr, (const u8 *)buffer + sizeof(h), sizeof(cdr));
	memset(&cdr_stat, 0, sizeof(cdr_stat));
	cdr_stat.Type = h.type; cdr_stat.Status = h.status; cdr_stat.nodisk = h.nodisk; cdr_stat.mode1 = h.mode1;
	return 0; /* no disk read, events, callbacks, CPU/HW writes or SPU volume */
}
int pcsx_backend_cd_overlaps(const void *ptr, size_t bytes)
{
	uintptr_t x = (uintptr_t)ptr;
#define CDR_OVERLAP(v) do { uintptr_t y = (uintptr_t)&(v); \
	if (bytes && (x <= y ? y - x < bytes : x - y < sizeof(v))) return 1; } while (0)
	CDR_OVERLAP(cdr); CDR_OVERLAP(cdr_stat); CDR_OVERLAP(read_buf);
#undef CDR_OVERLAP
	return 0;
}
"""
out.with_name("cdrom_state_layout.h").write_text(
    "/* Generated from the pinned real CD controller; native same-build layout. */\n"
    "#include \"cdrom.h\"\n" + layout)
out.write_text("/* Native adaptation; see prepare_cdrom.py and upstream.json. */\n"
               "extern int pcsx_pico_cd_pregap(int track);\n" + text +
               "\n#include <stdint.h>\n#include <stddef.h>\n" + layout + codec)
print("Pinned CD controller retained; typed continuation, saved-CPU command/DMA clocks and guarded native codec exposed")
