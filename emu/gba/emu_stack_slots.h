/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef EMU_STACK_SLOTS_H
#define EMU_STACK_SLOTS_H
/* Existing IDs and their fixed addresses are part of the parked-thread ABI. */
enum { EMU_STACK_GBC, EMU_STACK_SNES, EMU_STACK_GENESIS, EMU_STACK_NES,
       EMU_STACK_LYNX, EMU_STACK_PCE, EMU_STACK_NEO, EMU_STACK_PS1,
       EMU_STACK_SATURN, EMU_STACK_COUNT };
#define EMU_STACK_BYTES 0x00040000u
#endif
