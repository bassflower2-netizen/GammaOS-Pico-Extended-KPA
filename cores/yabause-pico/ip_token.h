/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_IP_TOKEN_H
#define PICO_SATURN_IP_TOKEN_H
#include <stddef.h>
/* Internal IP metadata helper, not final overlay ABI. The source window and
 * destination must be disjoint; their capacities are supplied by the fixed IP
 * layout. Zero-fill destination, skip ASCII whitespace only within the source
 * window, copy one bounded token and retain a NUL byte. NULL source is empty. */
void SaturnOwnedIPToken(char *,size_t,const char *,size_t);
#endif
