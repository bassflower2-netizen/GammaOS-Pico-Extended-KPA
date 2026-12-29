/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_IMAGE_H
#define PICO_SATURN_IMAGE_H
#include <stddef.h>
#include <stdint.h>
#define SATURN_IMAGE_MAX (16u*1024u*1024u)
#define SATURN_IMAGE_ALIGN 4096u
#if defined(__arm__)
#define SATURN_IMAGE_MACHINE 40u
#elif defined(__x86_64__)
#define SATURN_IMAGE_MACHINE 62u
#elif defined(__aarch64__)
#define SATURN_IMAGE_MACHINE 183u /* EM_AARCH64; local ARM64 host builds */
#else
#error Unsupported Saturn flat-image target
#endif
struct saturn_image {void *base;size_t bytes;uintptr_t query;uint32_t identity;};
/* Load into disjoint caller-owned executable storage, without invoking code.
 * Source bytes must remain immutable through this call.
 * Exact bytes/target/ABI/CRC and all ordered fixups are checked before writes.
 * The expected CRC comes from the matching build manifest, not the input file.
 * CRC detects wrong builds/corruption; it does not authenticate executable code.
 * Caller performs instruction/data-cache synchronization before query/seed.
 * Image storage remains borrowed until the returned API has no retained session.
 * On error (-1), storage and output are unchanged; success (0) zeroes all BSS,
 * copies data and rebases local pointers. No ELF/POSIX loader is required. */
int saturn_image_load(void *,size_t,const void *,size_t,uint32_t,struct saturn_image *);
#endif
