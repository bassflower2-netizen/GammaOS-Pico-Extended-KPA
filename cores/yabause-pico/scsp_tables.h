/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_SATURN_SCSP_TABLES_H
#define PICO_SATURN_SCSP_TABLES_H
#include <stdint.h>
/* Internal immutable results of the pinned SCSP initialization equations.
 * No target floating-point transcendental library or mutable session state. */
unsigned SaturnOwnedSCSPAttack(unsigned);
unsigned SaturnOwnedSCSPLevel(unsigned);
/* Native bring-up probe of the actual engine tables, not final overlay ABI. */
uint32_t SaturnOwnedSCSPTable(unsigned,unsigned);
#endif
