/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_BLOB_RUNTIME_H
#define PICO_PS1_BLOB_RUNTIME_H
#include "ps1_blob_abi.h"
#include <stddef.h>
int ps1_blob_heap_bind(void *, size_t, const struct ps1_blob_host *);
int ps1_blob_heap_overlaps(const void *, size_t);
#endif
