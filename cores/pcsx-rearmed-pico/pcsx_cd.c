/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pcsx_cd.h"
#include "pcsx_gpu.h"
#include "pcsx_spu.h"
#include "pcsx_bios.h"
#include "cdrom.h"
#include "cdrom-async.h"
#include "psxevents.h"
#include "ppf.h"
#include "misc.h"
#include "psxbios.h"
#include "psxinterpreter.h"
#include <string.h>

static struct ps1_disc image;
static uint8_t sector[PS1_DISC_SECTOR_BYTES];
static uint32_t cached_lba;
static int live, busy, cached;
unsigned char *sbi_sectors; /* no optional external patches/subchannels loaded */
int sbi_len;

int pcsx_pico_cd_live(void) { return live || busy; }
static int transition(void)
{
	return pcsx_pico_gpu_state() == PCSX_GPU_TRANSITION ||
		pcsx_pico_spu_state() == PCSX_SPU_TRANSITION ||
		pcsx_pico_bios_state() == PCSX_BIOS_TRANSITION;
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
int pcsx_pico_cd_open(const fat_file *file)
{
	struct ps1_disc candidate;
	if (live || busy || transition()) return PCSX_CD_BUSY;
	if (psxCpu != &psxInt || !psxRegs.ptrs.psxM || !psxRegs.ptrs.psxH ||
		pcsx_pico_gpu_state() != PCSX_GPU_OPEN || pcsx_pico_spu_state() != PCSX_SPU_OPEN ||
		ps1_disc_open(file, &candidate)) return PCSX_CD_ARGUMENT;
	busy = 1;
	if (ps1_disc_read(&candidate, 0, sector, sizeof(sector))) {
		busy = 0; return PCSX_CD_MEDIA;
	}
	image = candidate; cached = 1; cached_lba = 0; live = 1;
	cdrReset(); cancel(); busy = 0;
	return PCSX_CD_OK;
}
int pcsx_pico_cd_close(void)
{
	if (busy || transition()) return PCSX_CD_BUSY;
	if (!live) return PCSX_CD_OK;
	busy = 1; live = cached = 0;
	memset(sector, 0, sizeof(sector)); memset(&image, 0, sizeof(image));
	cdrReset(); cancel(); busy = 0;
	return PCSX_CD_OK;
}
int pcsx_pico_cd_load_boot(void)
{
	struct ps1_iso iso;
	ps1_exe_info info;
	int rc;
	if (busy || transition() || !live || psxCpu != &psxInt || !psxRegs.ptrs.psxM ||
		pcsx_pico_bios_state() != PCSX_BIOS_READY ||
		pcsx_pico_gpu_state() != PCSX_GPU_OPEN || pcsx_pico_spu_state() != PCSX_SPU_OPEN)
		return PS1_ISO_ARGUMENT;
	busy = 1;
	rc = ps1_iso_mount(&image, &iso);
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
static int lba_from_msf(const unsigned char *time, uint32_t *lba)
{
	unsigned absolute;
	if (!live || !time || time[0] >= 100 || time[1] >= 60 || time[2] >= 75) return -1;
	absolute = ((time[0] * 60u + time[1]) * 75u) + time[2]; /* binary MSF at cdra boundary */
	if (absolute < 150u || absolute - 150u >= image.sectors) return -1;
	*lba = absolute - 150u;
	return 0;
}
int cdra_getTN(unsigned char *tn)
{
	if (!tn || !live) return -1;
	tn[0] = tn[1] = 1; return 0;
}
int cdra_getTD(int track, unsigned char *time)
{
	unsigned absolute;
	if (!live || !time || track < 0 || track > 1) return -1;
	absolute = track ? 150u : image.sectors + 150u;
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
	return 0;
}
int cdra_readTrack(const unsigned char *time)
{
	uint32_t lba;
	int rc;
	if (busy) return -1;
	if (lba_from_msf(time, &lba)) { cached = 0; memset(sector, 0, sizeof(sector)); return -1; }
	if (cached && cached_lba == lba) return 0;
	busy = 1; cached = 0;
	rc = ps1_disc_read(&image, lba, sector, sizeof(sector));
	if (!rc) { cached = 1; cached_lba = lba; }
	busy = 0;
	return rc ? -1 : 0;
}
void *cdra_getBuffer(void) { return live && cached ? sector + 12 : NULL; }
int cdra_prefetch(unsigned char m, unsigned char s, unsigned char f, int audio)
{
	const unsigned char time[] = {m, s, f};
	uint32_t lba;
	if (audio || lba_from_msf(time, &lba)) return -1;
	return cached && cached_lba == lba; /* hint only; no speculative I/O */
}
int cdra_readSub(const unsigned char *time, void *buffer)
{ (void)time; (void)buffer; return -1; } /* controller generates its real TOC-derived sub-Q */
int cdra_readCDDA(const unsigned char *time, void *buffer)
{
	(void)time;
	if (buffer) memset(buffer, 0, PS1_DISC_SECTOR_BYTES);
	return -1; /* audio tracks are not represented by this media interface */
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
