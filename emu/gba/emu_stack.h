/*
 * emu_stack.h - the emulator threads' stacks, out of the LK heap.
 *
 * The heap is only what the LK image leaves below its end of RAM (a few hundred KB), and each
 * core's thread wants 256 KB: the first eight stacks live in the fixed DRAM window;
 * Saturn has a separate boot reservation (ayaneo_emu_stack, ayaneo_rewind.c).
 * A slot per persistent core avoids reusing a parked thread's stack.
 */
#ifndef EMU_STACK_H
#define EMU_STACK_H

#include <kernel/thread.h>
#include "emu_stack_slots.h"

extern void *ayaneo_emu_stack(unsigned int slot, unsigned int size);

/* Preserve the old cores' heap fallback; Saturn requires its reserved slot. */
static inline thread_t *emu_thread_create(const char *name, thread_start_routine entry, void *arg,
					  int priority, unsigned int slot, unsigned int stack_size)
{
	void *stack = ayaneo_emu_stack(slot, stack_size);
	if (stack)
		return thread_create_on_stack(name, entry, arg, priority, stack, stack_size);
	/* Saturn's persistent worker must never fall back into the small LK heap. */
	if (slot == EMU_STACK_SATURN)
		return 0;
	return thread_create(name, entry, arg, priority, stack_size);
}

#endif
