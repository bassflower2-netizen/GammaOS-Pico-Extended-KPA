/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_ERRORS_H
#define PICO_SATURN_ERRORS_H
#include <stdarg.h>
void SaturnOwnedError(int,const void *);
void SaturnOwnedErrorV(const char *,va_list);
#endif
