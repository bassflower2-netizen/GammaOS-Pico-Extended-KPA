#include "emu_ownership.h"
#include <kernel/thread.h>

#ifdef KONKR_KPA
/* KPA LK uses one CPU. Its scheduler's critical section makes admission
 * atomic with respect to the frontend, emulator and debug threads. */
static enum emu_core_id current_owner;

int emu_core_acquire(enum emu_core_id core)
{
    int accepted = 0;
    enter_critical_section();
    if (core >= EMU_CORE_GBA && core < EMU_CORE_COUNT && !current_owner) {
        current_owner = core;
        accepted = 1;
    }
    exit_critical_section();
    return accepted;
}

void emu_core_release(enum emu_core_id core)
{
    enter_critical_section();
    if (current_owner == core)
        current_owner = 0;
    exit_critical_section();
}
#endif
