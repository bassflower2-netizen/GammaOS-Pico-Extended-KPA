/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_STATE_FILE_H
#define PICO_PS1_STATE_FILE_H
#include "../../cores/pcsx-rearmed-pico/ps1_blob_abi.h"
#define PS1_STATE_FILE_HEADER 256u
#define PS1_STATE_FILE_MAX_RECORD (32u * 1024u * 1024u)
#define PS1_STATE_FILE_DIRECTORY "/saves/ps1"
#define PS1_STATE_FILE_EXPORT_NAME "EXPORT.PS1"
/* Format 1: PS1STATE, LE version/header/total/record sizes, core ABI,
 * CD/region/fractional/cards/identity format, build[32], media[32],
 * record SHA-256[32], header SHA-256[32], then 80 zero reserved bytes.
 * Header SHA hashes all 256 bytes with its own field zeroed. Opaque payload
 * follows, with no capacity padding. SHA/framing is NOT external restore
 * authorization; the backend's private per-open record identity is retained. */
int ps1_state_file_pack(void *,uint32_t,const struct ps1_blob_identity *,
                        const void *,uint32_t,uint32_t *);
/* Nonmutating exact-size/profile/reserved-byte/header-and-body SHA check.
 * Caller retains stable disjoint identity/image for this synchronous call. */
int ps1_state_file_check(const void *,uint32_t,const struct ps1_blob_identity *,uint32_t);
#endif
