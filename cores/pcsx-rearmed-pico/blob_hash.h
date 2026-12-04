/* SPDX-License-Identifier: GPL-2.0-or-later; portable adapter to repository AVB SHA-256. */
#ifndef PS1_BLOB_HASH_H
#define PS1_BLOB_HASH_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
    uint32_t h[8]; uint64_t tot_len; size_t len;
    uint8_t block[128], buf[32];
} Ps1BlobHash;
void ps1_blob_hash_init(Ps1BlobHash *);
void ps1_blob_hash_update(Ps1BlobHash *, const uint8_t *, size_t);
uint8_t *ps1_blob_hash_final(Ps1BlobHash *);
#endif
