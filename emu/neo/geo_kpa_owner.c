#include "geo_kpa_owner.h"
#include "../ayaneo_rewind.h"
#include "../gba/emu_ownership.h"
#include <platform/pico_bt.h>

static const struct geo_session_range live_ranges[] = {
    /* Fixed LK/core memory before the shared overlay. */
    { 0x40000000u, GEO_BLOB_VMA - 0x40000000u },
    /* Menu, GBA heap, language, writer, stacks, library and archive buffers. */
    { GEO_BLOB_VMA + GEO_BLOB_SLOT_SIZE,
      0x63600000u - (GEO_BLOB_VMA + GEO_BLOB_SLOT_SIZE) },
    { BT_EMI_PA, PICO_NET_MEM_END - BT_EMI_PA }
};

static int acquire(void *context, void **arena, uint32_t *bytes,
                   const struct geo_session_range **live, uint32_t *count)
{
    (void)context;
    if (!emu_core_acquire(EMU_CORE_NEO))
        return -1;

    unsigned int capacity = 0;
    void *base = ayaneo_neo_arena_reserve(&capacity);
    if (!base) {
        emu_core_release(EMU_CORE_NEO);
        return -1;
    }
    *arena = base;
    *bytes = capacity;
    *live = live_ranges;
    *count = sizeof live_ranges / sizeof live_ranges[0];
    return 0;
}

static void release(void *context)
{
    (void)context;
    emu_core_release(EMU_CORE_NEO);
}

int geo_kpa_begin_selected(fat_vol *volume, const char *directory,
                          uint32_t cluster, uint32_t size,
                          uint8_t allocation_flags, uint32_t mode)
{
    static const struct geo_lk_owner owner = { 0, acquire, release };
    return geo_lk_begin_owned(volume, directory, cluster, size,
                              allocation_flags, mode, &owner);
}
