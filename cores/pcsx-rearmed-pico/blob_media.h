/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PS1_BLOB_MEDIA_H
#define PS1_BLOB_MEDIA_H
#include "../../emu/ps1/ps1_media.h"
#define PS1_MEDIA_HASH_BYTES 32u
#define PS1_MEDIA_HASH_LIMIT (1024u * 1024u * 1024u)
/* Versioned SHA-256 of exact EXE bytes or normalized CD geometry plus every
 * complete source file, including audio and unused prefixes. Explicit LE
 * integers; no pointers, FAT placement, filenames, CUE comments or padding.
 * Equivalent single-track cooked ISO/CUE selections have the same identity.
 * Complete source sizes must total <=1 GiB. Keep media/volume readonly and
 * stable throughout; no allocation or writes. A private cached cluster cursor
 * makes the bounded reads linear without changing the shared FAT ABI.
 * tick runs before selection and
 * after each <=4096-byte read, for a cooperative watchdog/cancellation service.
 * Returns PS1_ISO_*; aborted/short reads return IO. Output publishes only on
 * success. This is content identity, not permission to load external states. */
int ps1_blob_media_identity(fat_vol *,const char *,unsigned cd,uint8_t out[32],
                            int (*tick)(void *),void *context);
#endif
