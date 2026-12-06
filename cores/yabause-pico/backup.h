/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_BACKUP_H
#define PICO_SATURN_BACKUP_H
#include <stddef.h>
#include <stdint.h>
#define SATURN_BACKUP_BYTES 0x10000u
#define SATURN_BACKUP_TOKEN "GammaOS-owned-Saturn-backup"
/* Internal native load service, not overlay ABI. Exact raw 64 KiB T1 image;
 * NULL/zero requests the engine's original blank format. Source is borrowed
 * only during begin, copied once into the admitted arena, then forgotten. */
int saturn_backup_bind(const void *,size_t,void *,size_t);
void saturn_backup_release(void);
int saturn_backup_present(void);
int saturn_backup_fault(void);
int SaturnOwnedBackupLoad(const char *,void *,uint32_t);
#endif
