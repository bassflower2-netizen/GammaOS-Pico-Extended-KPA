#ifndef EMU_OWNERSHIP_H
#define EMU_OWNERSHIP_H

/* Admission is held from the caller's launch request through the worker's
 * done event. GBA holds it from pre-frame through its vblank handoff. */
enum emu_core_id {
    EMU_CORE_GBA = 1, EMU_CORE_GBC, EMU_CORE_SNES, EMU_CORE_GENESIS,
    EMU_CORE_NES, EMU_CORE_LYNX, EMU_CORE_PCE, EMU_CORE_NEO,
    EMU_CORE_PS1, EMU_CORE_SATURN,
    EMU_CORE_COUNT
};

#ifdef KONKR_KPA
int emu_core_acquire(enum emu_core_id core);
void emu_core_release(enum emu_core_id core);
#else
static inline int emu_core_acquire(enum emu_core_id core) { (void)core; return 1; }
static inline void emu_core_release(enum emu_core_id core) { (void)core; }
#endif
#endif
