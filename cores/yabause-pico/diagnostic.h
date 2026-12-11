/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_DIAGNOSTIC_H
#define PICO_SATURN_DIAGNOSTIC_H
#include <stdint.h>
#define SATURN_DIAGNOSTIC_TEXT 256u
struct saturn_diagnostic {
    uint32_t size,length,truncated,dropped;
    char text[SATURN_DIAGNOSTIC_TEXT];
};
/* Internal service, not final overlay ABI. Preserve the first core error until
 * guarded publication. Callback borrows a snapshot only during its call.
 * Later messages are counted, recursive callback messages ignored. */
void saturn_diagnostic_bind(void *,void (*)(void *,const struct saturn_diagnostic *));
void SaturnOwnedDiagnostic(const char *);
void saturn_diagnostic_flush(void);
void saturn_diagnostic_release(void);
#endif
