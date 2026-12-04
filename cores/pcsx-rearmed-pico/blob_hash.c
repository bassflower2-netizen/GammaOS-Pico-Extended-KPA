/* SPDX-License-Identifier: GPL-2.0-or-later
 * Compile the repository's unchanged BSD-licensed AVB SHA-256 implementation.
 * Its full source notice and AOSP header notice accompany native artifacts.
 * Replace only AVB's platform header/types and memory-service dependencies. */
#include "blob_hash.h"
#include <string.h>
#define AVB_COMPILATION
#define AVB_SHA_H_
#define AVB_SHA256_BLOCK_SIZE 64
#define AvbSHA256Ctx Ps1BlobHash
#define avb_memcpy memcpy
#define avb_memset memset
#define avb_sha256_init ps1_blob_hash_init
#define avb_sha256_update ps1_blob_hash_update
#define avb_sha256_final ps1_blob_hash_final
#include "../../platform/common/avb/libavb/avb_sha256.c"
