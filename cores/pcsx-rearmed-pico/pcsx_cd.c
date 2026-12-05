/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_cd.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_bios.h"
#include "pcsx_memory.h"
#include "pcsx_runtime.h"
#include "pcsx_state.h"
#include "cd_state_layout.h"
#include "../../include/lib/zlib.h"
#include "cdrom.h"
#include "cdrom-async.h"
#include "psxevents.h"
#include "ppf.h"
#include "misc.h"
#include "psxbios.h"
#include "psxinterpreter.h"
#include "psxhle.h"
#include <string.h>

static struct ps1_media medium;
static uint8_t sector[PS1_DISC_SECTOR_BYTES];
static uint32_t cached_lba;
static int live, busy, cached;
static int state_busy;
static uint64_t selection;
static int boot_phase, boot_result, identity_result;
unsigned char *sbi_sectors; /* no optional external patches/subchannels loaded */
int sbi_len;
char CdromId[10], CdromLabel[33];
int CdromFrontendId; /* no opaque desktop/frontend identity is assigned */

static void clear_identity(void)
{
	memset(CdromId, 0, sizeof(CdromId)); memset(CdromLabel, 0, sizeof(CdromLabel));
	CdromFrontendId = 0;
	boot_phase = PCSX_CD_BOOT_IDLE; boot_result = identity_result = 0;
}

size_t pcsx_backend_cd_state_bytes(void);
int pcsx_backend_cd_capture(void *, unsigned, unsigned, unsigned);
int pcsx_backend_cd_state_check(const void *, size_t, unsigned, unsigned, unsigned);
int pcsx_backend_cd_state_context_check(const void *, size_t, uint32_t, uint32_t);
int pcsx_backend_cd_state_restore(const void *, size_t, unsigned, unsigned, unsigned);
int pcsx_backend_cd_overlaps(const void *, size_t);
int pcsx_pico_cd_overlaps(const void *ptr, size_t bytes)
{
	uintptr_t x = (uintptr_t)ptr;
#define CD_OVERLAP(v) do { uintptr_t y = (uintptr_t)&(v); \
	if (bytes && (x <= y ? y - x < bytes : x - y < sizeof(v))) return 1; } while (0)
	CD_OVERLAP(medium); CD_OVERLAP(sector); CD_OVERLAP(cached_lba); CD_OVERLAP(live);
	CD_OVERLAP(busy); CD_OVERLAP(cached); CD_OVERLAP(state_busy); CD_OVERLAP(selection);
	CD_OVERLAP(boot_phase); CD_OVERLAP(boot_result); CD_OVERLAP(identity_result);
	CD_OVERLAP(CdromId); CD_OVERLAP(CdromLabel); CD_OVERLAP(CdromFrontendId);
	CD_OVERLAP(sbi_sectors); CD_OVERLAP(sbi_len);
#undef CD_OVERLAP
	if (live && medium.data.file.v) {
		uintptr_t y = (uintptr_t)medium.data.file.v;
		if (bytes && (x <= y ? y - x < bytes : x - y < sizeof(*medium.data.file.v))) return 1;
	}
	return pcsx_backend_cd_overlaps(ptr, bytes);
}
int pcsx_pico_cd_live(void) { return live || busy || state_busy; }
static int transition(void)
{
	return state_busy || pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION ||
		pcsx_pico_spu_state() == PCSX_SPU_TRANSITION ||
		pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION;
}
static int ready(void)
{
	return live && !busy && !transition() && Config.HLE && psxCpu == &psxInt &&
		psxRegs.ptrs.psxM && psxRegs.ptrs.psxH && psxRegs.ptrs.psxR &&
		psxRegs.ptrs.memRLUT && psxRegs.ptrs.memWLUT && !psxRegs.stop &&
		pcsx_pico_bios_state() == PCSX_BIOS_READY &&
		pcsx_pico_gpu_state() == PCSX_GPU_OPEN && pcsx_pico_spu_state() == PCSX_SPU_OPEN;
}
int pcsx_pico_cd_busy(void) { return busy || transition(); }
static int state_blocked(void)
{
	return busy || transition() || pcsx_pico_runtime_busy() || psxRegs.cpuInRecursion;
}
static int state_ready(void)
{
	return live && pcsx_pico_memory_state() == PCSX_MEMORY_OPEN && psxCpu == &psxInt &&
		psxRegs.ptrs.psxM && psxRegs.ptrs.psxH && psxRegs.ptrs.psxR &&
		pcsx_pico_gpu_state() == PCSX_GPU_OPEN && pcsx_pico_spu_state() == PCSX_SPU_OPEN &&
		!sbi_sectors && !sbi_len;
}
static uint32_t toc_crc(void)
{
	/* Immutable numeric geometry only: never hash host FAT/callback pointers,
	 * mutable FAT write caches, padding, filenames or file contents. The
	 * selection counter independently fences close/reopen of any medium. */
	const fat_vol *v = medium.data.file.v;
	uint32_t volume[] = {v->part_lba, v->fat_start, v->fat_sectors, v->data_start, v->root_start,
		v->root_sectors, v->root_cluster, v->total_clusters, v->bytes_per_sec, v->sec_per_clus,
		v->is_fat32, v->is_exfat, v->ex_spc, v->ex_heap_lba, v->ex_fat_lba, v->ex_fat_len};
	uint32_t crc = crc32(0, (const uint8_t *)volume, sizeof(volume));
	for (unsigned i = 0; i < medium.file_count; i++) {
		const fat_file *f = &medium.source[i].file;
		uint32_t file[] = {f->first_clus, f->size, f->ex_nofat, medium.source[i].source_bytes};
		crc = crc32(crc, (const uint8_t *)file, sizeof(file));
	}
	for (unsigned i = 0; i < medium.track_count; i++) {
		uint32_t track[] = {medium.track[i].start, medium.track[i].sectors, medium.track[i].mode,
			medium.track[i].file_index, medium.track[i].first_sector, medium.track[i].pregap,
			medium.track[i].stored_pregap};
		crc = crc32(crc, (const uint8_t *)track, sizeof(track));
	}
	return crc;
}
static void native_header(PcsxNativeCdState *h)
{
	memset(h, 0, sizeof(*h));
	h->tag = PCSX_NATIVE_CD_TAG; h->cached = cached; h->cached_lba = cached_lba;
	h->boot_phase = boot_phase; h->boot_result = boot_result; h->identity_result = identity_result;
	h->frontend_id = CdromFrontendId; h->sectors = medium.sectors; h->data_sectors = medium.data.sectors;
	h->first_sector = medium.data.first_sector; h->mode = medium.data.mode; h->source_bytes = medium.data.source_bytes;
	h->tracks = medium.track_count; h->files = medium.file_count; h->toc_crc = toc_crc(); h->selection = selection;
	memcpy(h->id, CdromId, sizeof(CdromId)); memcpy(h->label, CdromLabel, sizeof(CdromLabel));
}
size_t pcsx_pico_cd_snapshot_bytes(void)
{
	return sizeof(PcsxNativeCdState) + sizeof(sector) + pcsx_backend_cd_state_bytes();
}
int pcsx_pico_cd_capture(void *token)
{
	PcsxNativeCdState h;
	if (state_blocked()) return PCSX_CD_BUSY;
	if (!state_ready() || !token || !pcsx_pico_state_live()) return PCSX_CD_ARGUMENT;
	native_header(&h);
	if (SaveFuncs.write(token, &h, sizeof(h)) != sizeof(h) ||
		SaveFuncs.write(token, sector, sizeof(sector)) != sizeof(sector) ||
		pcsx_backend_cd_capture(token, medium.sectors, medium.track_count, medium.data.mode))
		return PCSX_CD_ENGINE;
	return PCSX_CD_OK;
}
int pcsx_pico_cd_snapshot_check(const void *buffer, size_t bytes)
{
	PcsxNativeCdState h;
	const uint8_t *p = buffer;
	unsigned id_end = 0, label_end = 0;
	if (!p || bytes != pcsx_pico_cd_snapshot_bytes() || bytes > (uintptr_t)-1 - (uintptr_t)p)
		return PCSX_CD_ARGUMENT;
	memcpy(&h, p, sizeof(h)); p += sizeof(h);
	if (h.tag != PCSX_NATIVE_CD_TAG || h.cached > 1 || h.boot_phase > PCSX_CD_BOOT_FAILED ||
		h.boot_phase == PCSX_CD_BOOT_LOADING || h.boot_result > 0 || h.boot_result < PS1_ISO_EXE ||
		h.identity_result > 0 || h.identity_result < PS1_ISO_EXE ||
		(h.boot_phase == PCSX_CD_BOOT_FAILED ? !h.boot_result : h.boot_result != 0) ||
		h.frontend_id || h.reserved0 || !h.selection || !h.sectors || h.sectors > PS1_DISC_MAX_SECTORS ||
		!h.data_sectors || h.data_sectors > h.sectors || h.cached_lba >= h.data_sectors ||
		(h.mode != PS1_DISC_MODE1 && h.mode != PS1_DISC_MODE2) ||
		(h.source_bytes != PS1_DISC_DATA_BYTES && h.source_bytes != PS1_DISC_SECTOR_BYTES) ||
		(h.source_bytes == PS1_DISC_DATA_BYTES && h.mode != PS1_DISC_MODE1) ||
		h.first_sector > UINT32_MAX / h.source_bytes ||
		h.data_sectors > UINT32_MAX / h.source_bytes - h.first_sector ||
		!h.tracks || h.tracks > PS1_MEDIA_MAX_TRACKS || !h.files || h.files > h.tracks) return PCSX_CD_FORMAT;
	for (unsigned i = 0; i < sizeof(h.reserved1); i++) if (h.reserved1[i]) return PCSX_CD_FORMAT;
	for (unsigned i = 0; i < sizeof(h.id); i++) id_end |= !h.id[i];
	for (unsigned i = 0; i < sizeof(h.label); i++) label_end |= !h.label[i];
	if (!id_end || !label_end) return PCSX_CD_FORMAT;
	if (!h.cached) {
		for (unsigned i = 0; i < sizeof(sector); i++) if (p[i]) return PCSX_CD_FORMAT;
	} else {
		unsigned absolute = h.cached_lba + 150u;
		if (p[0] || p[11] || p[15] != h.mode ||
			p[12] != absolute / 4500u / 10u * 16u + absolute / 4500u % 10u ||
			p[13] != absolute / 75u % 60u / 10u * 16u + absolute / 75u % 60u % 10u ||
			p[14] != absolute % 75u / 10u * 16u + absolute % 75u % 10u) return PCSX_CD_FORMAT;
		for (unsigned i = 1; i < 11; i++) if (p[i] != 255) return PCSX_CD_FORMAT;
		if (h.mode == PS1_DISC_MODE2 && (memcmp(p + 16, p + 20, 4) || !(p[18] & 8u) || (p[18] & 0x24u)))
			return PCSX_CD_FORMAT;
	}
	return pcsx_backend_cd_state_check(p + sizeof(sector), pcsx_backend_cd_state_bytes(),
		h.sectors, h.tracks, h.mode) ? PCSX_CD_FORMAT : PCSX_CD_OK;
}
int pcsx_pico_cd_snapshot_context_check(const void *buffer, size_t bytes, uint32_t pending, uint32_t dma_cycles)
{
	int rc = pcsx_pico_cd_snapshot_check(buffer, bytes);
	if (rc) return rc;
	return pcsx_backend_cd_state_context_check((const uint8_t *)buffer + sizeof(PcsxNativeCdState) + sizeof(sector),
		pcsx_backend_cd_state_bytes(), pending, dma_cycles) ? PCSX_CD_FORMAT : PCSX_CD_OK;
}
int pcsx_pico_cd_snapshot_compatible(const void *buffer, size_t bytes)
{
	PcsxNativeCdState h, current;
	if (state_blocked() || pcsx_pico_state_live()) return PCSX_CD_BUSY;
	if (!state_ready() || !buffer || bytes != pcsx_pico_cd_snapshot_bytes() ||
		bytes > (uintptr_t)-1 - (uintptr_t)buffer) return PCSX_CD_ARGUMENT;
	int rc = pcsx_pico_cd_snapshot_check(buffer, bytes);
	if (rc) return rc;
	memcpy(&h, buffer, sizeof(h)); native_header(&current);
	if ((h.boot_phase != PCSX_CD_BOOT_IDLE && (!Config.HLE || pcsx_pico_bios_state() != PCSX_BIOS_READY)) ||
		h.selection != selection || memcmp(&h.sectors, &current.sectors,
		offsetof(PcsxNativeCdState, selection) - offsetof(PcsxNativeCdState, sectors))) return PCSX_CD_ARGUMENT;
	return PCSX_CD_OK;
}
int pcsx_pico_cd_snapshot_reopen_check(const void *buffer, size_t bytes, struct pcsx_pico_cd_binding *out)
{
	PcsxNativeCdState h, current; void *token = NULL;
	uintptr_t a = (uintptr_t)buffer, b = (uintptr_t)out;
	if (state_blocked() || pcsx_pico_state_live()) return PCSX_CD_BUSY;
	if (!state_ready() || !out || sizeof(*out) > (uintptr_t)-1 - b ||
		!buffer || bytes > (uintptr_t)-1 - a ||
		(a <= b ? b - a < bytes : a - b < sizeof(*out))) return PCSX_CD_ARGUMENT;
	int rc = pcsx_pico_cd_snapshot_check(buffer, bytes);
	if (rc) return rc;
	memcpy(&h, buffer, sizeof(h)); native_header(&current);
	if (h.boot_phase != PCSX_CD_BOOT_COMPLETE || current.boot_phase != PCSX_CD_BOOT_COMPLETE ||
		memcmp(&h.sectors, &current.sectors, offsetof(PcsxNativeCdState, toc_crc) - offsetof(PcsxNativeCdState, sectors)) ||
		memcmp(h.id, current.id, sizeof(h.id)) || memcmp(h.label, current.label, sizeof(h.label))) return PCSX_CD_ARGUMENT;
	if (pcsx_pico_state_begin(out, sizeof(*out), PCSX_STATE_WRITE, &token)) return PCSX_CD_ARGUMENT;
	if (pcsx_pico_state_abort(token)) return PCSX_CD_BUSY;
	struct pcsx_pico_cd_binding plan = {current.selection, current.toc_crc};
	memcpy(out, &plan, sizeof(plan)); return PCSX_CD_OK;
}
int pcsx_pico_cd_snapshot_restore(const void *buffer, size_t bytes)
{
	PcsxNativeCdState h;
	void *token = NULL;
	if (state_blocked() || pcsx_pico_state_live()) return PCSX_CD_BUSY;
	if (!state_ready() || !buffer || bytes != pcsx_pico_cd_snapshot_bytes() ||
		bytes > (uintptr_t)-1 - (uintptr_t)buffer) return PCSX_CD_ARGUMENT;
	if (pcsx_pico_state_begin((void *)buffer, bytes, PCSX_STATE_READ, &token)) return PCSX_CD_ARGUMENT;
	if (pcsx_pico_state_abort(token)) return PCSX_CD_BUSY;
	int rc = pcsx_pico_cd_snapshot_compatible(buffer, bytes);
	if (rc) return rc;
	memcpy(&h, buffer, sizeof(h));
	state_busy = 1;
	rc = pcsx_backend_cd_state_restore((const uint8_t *)buffer + sizeof(h) + sizeof(sector),
		pcsx_backend_cd_state_bytes(), h.sectors, h.tracks, h.mode);
	if (!rc) {
		cached = h.cached; cached_lba = h.cached_lba; boot_phase = h.boot_phase;
		boot_result = h.boot_result; identity_result = h.identity_result; CdromFrontendId = h.frontend_id;
		memcpy(CdromId, h.id, sizeof(CdromId)); memcpy(CdromLabel, h.label, sizeof(CdromLabel));
		memcpy(sector, (const uint8_t *)buffer + sizeof(h), sizeof(sector));
	}
	state_busy = 0;
	return rc ? PCSX_CD_ENGINE : PCSX_CD_OK;
}
int pcsx_pico_cd_boot_status(void) { return boot_phase; }
int pcsx_pico_cd_boot_error(void) { return boot_result; }
int pcsx_pico_cd_boot_begin(void)
{
	u32 opcode = SWAPu32(0xec000000u | hleop_bootstrap);
	if (!ready() || boot_phase != PCSX_CD_BOOT_IDLE ||
		memcmp(psxRegs.ptrs.psxR, &opcode, sizeof(opcode))) return PS1_ISO_ARGUMENT;
	boot_phase = PCSX_CD_BOOT_ARMED; boot_result = 0;
	psxRegs.pc = PCSX_CD_BOOT_PC;
	psxCpu->Notify(R3000ACPU_NOTIFY_AFTER_LOAD, NULL);
	return PS1_ISO_OK;
}
void pcsx_pico_cd_boot_failed(void)
{
	if (boot_phase != PCSX_CD_BOOT_FAILED) {
		boot_phase = PCSX_CD_BOOT_FAILED; boot_result = PS1_ISO_ARGUMENT;
	}
}
static void cancel(void)
{
	psxRegs.interrupt &= ~((1u << PSXINT_CDR) | (1u << PSXINT_CDREAD) |
		(1u << PSXINT_CDRLID) | (1u << PSXINT_CDRDMA));
	HW_DMA3_CHCR &= SWAPu32(~0x11000000u);
	psxHwWriteDmaIcr32((psxHu32(0x10f4) & 0x00ffffffu) | (1u << 27));
	psxHwWriteIstat(~4u);
	schedule_timeslice(&psxRegs);
}
static int open_ready(void)
{
	return psxCpu == &psxInt && psxRegs.ptrs.psxM && psxRegs.ptrs.psxH &&
		pcsx_pico_gpu_state() == PCSX_GPU_OPEN && pcsx_pico_spu_state() == PCSX_SPU_OPEN;
}
static int bind_medium(const struct ps1_media *candidate)
{
	if (selection == UINT64_MAX) return PCSX_CD_MEDIA;
	if (ps1_disc_read(&candidate->data, 0, sector, sizeof(sector))) return PCSX_CD_MEDIA;
	selection++;
	medium = *candidate; cached = 1; cached_lba = 0; live = 1;
	clear_identity();
	cdrReset(); cancel();
	return PCSX_CD_OK;
}
int pcsx_pico_cd_open(const fat_file *file)
{
	struct ps1_media candidate;
	int rc;
	if (live || busy || transition()) return PCSX_CD_BUSY;
	memset(&candidate, 0, sizeof(candidate));
	if (!open_ready() || ps1_disc_open(file, &candidate.data)) return PCSX_CD_ARGUMENT;
	candidate.track_count = 1; candidate.sectors = candidate.track[0].sectors = candidate.data.sectors;
	candidate.track[0].mode = candidate.data.mode;
	candidate.file_count = 1; candidate.source[0].file = candidate.data.file;
	candidate.source[0].source_bytes = candidate.data.source_bytes;
	busy = 1; rc = bind_medium(&candidate); busy = 0;
	return rc;
}
int pcsx_pico_cd_open_path(fat_vol *vol, const char *path)
{
	struct ps1_media candidate;
	int rc;
	if (live || busy || transition()) return PCSX_CD_BUSY;
	if (!open_ready() || !vol || !path) return PCSX_CD_ARGUMENT;
	busy = 1;
	rc = ps1_media_open_toc(vol, path, &candidate);
	if (!rc) rc = bind_medium(&candidate);
	else rc = rc == PS1_ISO_ARGUMENT ? PCSX_CD_ARGUMENT : PCSX_CD_MEDIA;
	busy = 0; return rc;
}
int pcsx_pico_cd_close(void)
{
	if (busy || transition()) return PCSX_CD_BUSY;
	if (!live) return PCSX_CD_OK;
	busy = 1; live = cached = 0;
	memset(sector, 0, sizeof(sector)); memset(&medium, 0, sizeof(medium));
	clear_identity();
	cdrReset(); cancel(); busy = 0;
	return PCSX_CD_OK;
}
int CheckCdrom(void)
{
	struct ps1_iso iso;
	struct ps1_iso_boot boot;
	unsigned region;
	int rc;
	if (!live || busy || transition() || !Config.HLE || psxCpu != &psxInt ||
		pcsx_pico_bios_state() == PCSX_BIOS_CLOSED) { identity_result = PS1_ISO_ARGUMENT; return -1; }
	busy = 1;
	rc = ps1_iso_mount(&medium.data, &iso);
	if (!rc) rc = ps1_iso_boot_inspect(&iso, &boot);
	if (!rc && boot.region && Config.PsxAuto &&
		Config.PsxType != (boot.region == PS1_ISO_REGION_EU ? PSX_TYPE_PAL : PSX_TYPE_NTSC))
		rc = PS1_ISO_UNSUPPORTED; /* preflight/select region before cold clock setup */
	if (!rc) {
		memcpy(CdromId, boot.id, sizeof(CdromId)); memcpy(CdromLabel, boot.label, sizeof(CdromLabel));
		CdromFrontendId = 0;
		region = boot.region;
		if (region) Config.PsxRegion = region == PS1_ISO_REGION_EU ? PSX_REGION_EU :
			region == PS1_ISO_REGION_JP ? PSX_REGION_JP : PSX_REGION_US;
	}
	busy = 0;
	identity_result = rc;
	return rc ? -1 : 0;
}
int pcsx_pico_cd_load_boot(void)
{
	struct ps1_iso iso;
	ps1_exe_info info;
	int rc;
	if (!ready() || (boot_phase != PCSX_CD_BOOT_IDLE && boot_phase != PCSX_CD_BOOT_LOADING))
		return PS1_ISO_ARGUMENT;
	busy = 1;
	rc = ps1_iso_mount(&medium.data, &iso);
	if (!rc) rc = ps1_iso_load_boot(&iso, psxRegs.ptrs.psxM, PS1_RAM_BYTES, &info);
	if (!rc) {
		/* Fixed supported TCB/EVENT counts were validated before any body read.
		 * Actual HLE services remain live; no new CPU/clock/device reset. */
		psxBiosCnfLoaded(4, 16, info.sp);
		psxCpu->Clear(info.load_address, info.load_size / 4u);
		psxRegs.pc = info.pc; psxRegs.GPR.n.gp = info.gp;
		psxRegs.GPR.n.t0 = psxRegs.GPR.n.sp = psxRegs.GPR.n.fp = info.sp;
		psxRegs.GPR.n.t3 = info.pc;
		psxCpu->Notify(R3000ACPU_NOTIFY_AFTER_LOAD, NULL);
	}
	busy = 0;
	return rc;
}
int LoadCdromMainExe(const char *save_path)
{
	int rc;
	/* This is a read-only native entry, not the desktop executable-dump API. */
	if (save_path || boot_phase != PCSX_CD_BOOT_ARMED || !ready()) return -1;
	boot_phase = PCSX_CD_BOOT_LOADING;
	if (CheckCdrom()) rc = identity_result;
	else rc = pcsx_pico_cd_load_boot();
	boot_result = rc;
	boot_phase = rc ? PCSX_CD_BOOT_FAILED : PCSX_CD_BOOT_COMPLETE;
	return rc ? -1 : 0;
}
static int ram_range(unsigned address, unsigned bytes, unsigned *offset)
{
	unsigned segment = address & 0xe0000000u, physical = address & 0x1fffffffu;
	if ((segment != 0 && segment != 0x80000000u && segment != 0xa0000000u) ||
		physical >= PS1_RAM_BYTES || bytes > PS1_RAM_BYTES - physical) return 0;
	*offset = physical; return 1;
}
int pcsx_pico_cd_guest_path(unsigned address, unsigned exec_address, unsigned exec_bytes,
	const char *directory, unsigned directory_bytes, char *out, unsigned capacity)
{
	char input[PS1_ISO_PATH_BYTES + 6u], result[PS1_ISO_PATH_BYTES];
	unsigned offset, unused, length = 0, at = 0, n = 0;
	int absolute = 0;
	if (!psxRegs.ptrs.psxM || !out || !directory || !directory_bytes || !exec_bytes ||
		(exec_address & 3u) || !ram_range(exec_address, exec_bytes, &unused) ||
		!ram_range(address, 1, &offset)) return -1;
	while (length < sizeof(input) && length < PS1_RAM_BYTES - offset && psxRegs.ptrs.psxM[offset + length]) {
		input[length] = psxRegs.ptrs.psxM[offset + length]; length++;
	}
	if (length == sizeof(input) || length == PS1_RAM_BYTES - offset || !length) return -1;
	input[length] = 0;
	if (length >= 6 && (input[0] == 'c' || input[0] == 'C') &&
		(input[1] == 'd' || input[1] == 'D') && (input[2] == 'r' || input[2] == 'R') &&
		(input[3] == 'o' || input[3] == 'O') && (input[4] == 'm' || input[4] == 'M') && input[5] == ':') {
		at = 6; absolute = 1;
	}
	if (input[at] == '/' || input[at] == '\\') { at++; absolute = 1; }
	if (!absolute) {
		while (n < directory_bytes && n < sizeof(result) - 1 && directory[n]) {
			result[n] = directory[n]; n++;
		}
		if (n == directory_bytes || (n == sizeof(result) - 1 && directory[n])) return -1;
		while (n && (result[n - 1] == '/' || result[n - 1] == '\\')) n--;
		if (n) { if (n >= sizeof(result) - 1) return -1; result[n++] = '/'; }
	}
	if (at == length || length - at >= sizeof(result) - n) return -1;
	memcpy(result + n, input + at, length - at + 1); n += length - at;
	if (capacity <= n) return -1;
	memcpy(out, result, n + 1); return 0;
}
/* Actual HLE provider: the pinned A0 service supplies a bounded host path and
 * C-owned EXE_HEADER/time storage. No PC/GP/SP or host file operations here. */
int LoadCdromFile(const char *path, int full, EXE_HEADER *head, u8 *time)
{
	struct ps1_iso iso;
	struct ps1_iso_extent file;
	ps1_exe_info info;
	u8 header[PS1_EXE_HEADER_BYTES], next[3];
	unsigned length = 0;
	uint32_t done = 0, absolute;
	int rc;
	if (busy || transition() || !live || !Config.HLE || psxCpu != &psxInt || !psxRegs.ptrs.psxM ||
		pcsx_pico_bios_state() != PCSX_BIOS_READY || !path || !head || (full != 0 && full != 1)) return -1;
	while (length < PS1_ISO_PATH_BYTES && path[length]) length++;
	if (!length || length == PS1_ISO_PATH_BYTES) return -1;
	busy = 1;
	rc = ps1_iso_mount(&medium.data, &iso);
	if (!rc) rc = ps1_iso_find(&iso, path, &file);
	if (!rc && file.bytes < sizeof(header)) rc = PS1_ISO_EXE;
	if (!rc) rc = ps1_iso_read(&iso, &file, 0, header, sizeof(header));
	if (!rc) rc = ps1_exe_inspect(header, file.bytes, &info);
	if (!rc && full && info.ram_offset < 0x10000u) rc = PS1_ISO_EXE;
	if (rc) { busy = 0; return -1; }
	absolute = file.lba + 1u + (full ? info.load_size / 2048u + !!(info.load_size % 2048u) : 0u) + 150u;
	next[0] = (u8)((absolute / 4500u / 10u) * 16u + absolute / 4500u % 10u);
	next[1] = (u8)((absolute / 75u % 60u / 10u) * 16u + absolute / 75u % 60u % 10u);
	next[2] = (u8)((absolute % 75u / 10u) * 16u + absolute % 75u % 10u);
	while (full && done < info.load_size) {
		uint32_t n = info.load_size - done;
		if (n > 2048u) n = 2048u;
		if (ps1_iso_read(&iso, &file, PS1_EXE_HEADER_BYTES + done, psxRegs.ptrs.psxM + info.ram_offset + done, n)) {
			memset(psxRegs.ptrs.psxM + info.ram_offset, 0, info.load_size); busy = 0; return -1;
		}
		done += n;
	}
	if (full) psxCpu->Clear(info.load_address, info.load_size / 4u);
	memcpy(head, header, sizeof(*head));
	if (time) memcpy(time, next, sizeof(next));
	busy = 0; return 0;
}
static int lba_from_msf(const unsigned char *time, uint32_t *lba)
{
	unsigned absolute;
	if (!live || !time || time[0] >= 100 || time[1] >= 60 || time[2] >= 75) return -1;
	absolute = ((time[0] * 60u + time[1]) * 75u) + time[2]; /* binary MSF at cdra boundary */
	if (absolute < 150u || absolute - 150u >= medium.sectors) return -1;
	*lba = absolute - 150u;
	return 0;
}
int cdra_getTN(unsigned char *tn)
{
	if (!tn || !live) return -1;
	tn[0] = 1; tn[1] = medium.track_count; return 0;
}
int pcsx_pico_cd_pregap(int track)
{
	return live && track > 1 && (unsigned)track <= medium.track_count ?
		(int)medium.track[track - 1].pregap : 0;
}
int cdra_getTD(int track, unsigned char *time)
{
	unsigned absolute;
	if (!live || !time || track < 0 || (unsigned)track > medium.track_count) return -1;
	absolute = 150u + (track ? medium.track[track - 1].start : medium.sectors);
	time[0] = absolute / 4500u; time[1] = absolute / 75u % 60u; time[2] = absolute % 75u;
	return 0;
}
int cdra_getStatus(struct CdrStat *status)
{
	if (!status) return -1;
	memset(status, 0, sizeof(*status));
	status->Type = live ? CDRT_DATA : CDRT_UNKNOWN;
	status->Status = live ? 0 : 0x10;
	status->nodisk = !live;
	status->mode1 = live && medium.data.mode == PS1_DISC_MODE1;
	return 0;
}
int cdra_readTrack(const unsigned char *time)
{
	uint32_t lba;
	int rc;
	if (busy) return -1;
	if (lba_from_msf(time, &lba) || lba >= medium.data.sectors) { cached = 0; memset(sector, 0, sizeof(sector)); return -1; }
	if (cached && cached_lba == lba) return 0;
	busy = 1; cached = 0;
	rc = ps1_disc_read(&medium.data, lba, sector, sizeof(sector));
	if (!rc) { cached = 1; cached_lba = lba; }
	busy = 0;
	return rc ? -1 : 0;
}
void *cdra_getBuffer(void) { return live && cached ? sector + 12 : NULL; }
int cdra_prefetch(unsigned char m, unsigned char s, unsigned char f, int audio)
{
	const unsigned char time[] = {m, s, f};
	uint32_t lba;
	if (lba_from_msf(time, &lba)) return -1;
	if (audio) return lba >= medium.data.sectors ? 0 : -1;
	if (lba >= medium.data.sectors) return -1;
	return cached && cached_lba == lba; /* hint only; no speculative I/O */
}
int cdra_readSub(const unsigned char *time, void *buffer)
{ (void)time; (void)buffer; return -1; } /* controller generates its real TOC-derived sub-Q */
int cdra_readCDDA(const unsigned char *time, void *buffer)
{
	uint32_t lba;
	int rc;
	if (!buffer || (uintptr_t)buffer > (uintptr_t)-1 - PS1_DISC_SECTOR_BYTES) return -1;
	if (busy || transition() || lba_from_msf(time, &lba)) {
		memset(buffer, 0, PS1_DISC_SECTOR_BYTES); return -1;
	}
	busy = 1; rc = ps1_media_read_cdda(&medium, lba, buffer, PS1_DISC_SECTOR_BYTES); busy = 0;
	return rc ? -1 : 0;
}
void CheckPPFCache(unsigned char *data, unsigned char m, unsigned char s, unsigned char f)
{ (void)data; (void)m; (void)s; (void)f; } /* optional patches are disabled */
/* Sub-Q CRC-16/CCITT, same init=0/final complement as pinned misc.c. */
u16 calcCrc(const u8 *data, int bytes)
{
	u16 crc = 0;
	if (!data || bytes < 0) return 0;
	for (int i = 0; i < bytes; i++) {
		crc ^= (u16)data[i] << 8;
		for (unsigned j = 0; j < 8; j++) crc = (u16)((crc << 1) ^ ((crc & 0x8000u) ? 0x1021u : 0));
	}
	return (u16)~crc;
}
