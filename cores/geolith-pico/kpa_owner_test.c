#include "../../emu/gba/emu_ownership.h"
#include "../../emu/neo/geo_kpa_owner.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>

static int critical_depth, reservations, unavailable, launch_error;
static const struct geo_lk_owner *held_owner;

void enter_critical_section(void) { assert(critical_depth++ == 0); }
void exit_critical_section(void) { assert(--critical_depth == 0); }

void *ayaneo_neo_arena_reserve(unsigned int *bytes)
{
    ++reservations;
    *bytes = unavailable ? 0 : 0x10000000u;
    return unavailable ? 0 : (void *)(uintptr_t)0x70000000u;
}

/* Drive the production owner callback. The separate LK lifecycle regression
 * covers this bridge's real failure/close and exactly-once release behavior. */
int geo_lk_begin_owned(fat_vol *volume, const char *directory,
                      uint32_t cluster, uint32_t size, uint8_t flags,
                      uint32_t mode, const struct geo_lk_owner *owner)
{
    assert(volume && directory && cluster == 2 && size == 4096);
    assert(!flags && mode == 1 && !held_owner);
    void *arena = 0;
    uint32_t bytes = 0, count = 0;
    const struct geo_session_range *live = 0;
    if (owner->acquire(owner->ctx, &arena, &bytes, &live, &count))
        return -1;
    assert(arena == (void *)(uintptr_t)0x70000000u && bytes == 0x10000000u);
    assert(live && count == 3);
    for (uint32_t i = 0; i < count; ++i) {
        uint64_t base = live[i].base, end = base + live[i].bytes;
        assert(end <= (uintptr_t)arena || base >= (uintptr_t)arena + bytes);
    }
    for (int id = EMU_CORE_GBA; id < EMU_CORE_COUNT; ++id)
        assert(!emu_core_acquire((enum emu_core_id)id));
    if (launch_error) {
        owner->release(owner->ctx);
        return launch_error;
    }
    held_owner = owner;
    return 0;
}

static int start(void)
{
    fat_vol volume = { .mounted = 1 };
    return geo_kpa_begin_selected(&volume, "/roms/neo", 2, 4096, 0, 1);
}

int main(void)
{
    assert(!emu_core_acquire(0) && !emu_core_acquire(EMU_CORE_COUNT));
    for (int id = EMU_CORE_GBA; id < EMU_CORE_NEO; ++id) {
        enum emu_core_id core = (enum emu_core_id)id;
        assert(emu_core_acquire(core));
        assert(start() == -1 && !reservations);
        emu_core_release(EMU_CORE_NEO); /* unrelated release cannot unpark it */
        assert(start() == -1 && !reservations);
        emu_core_release(core);
    }
    unavailable = 1;
    assert(start() == -1 && reservations == 1);
    assert(emu_core_acquire(EMU_CORE_GBA));
    emu_core_release(EMU_CORE_GBA);
    unavailable = 0;
    launch_error = -6;
    assert(start() == -6);
    assert(emu_core_acquire(EMU_CORE_PCE));
    emu_core_release(EMU_CORE_PCE);
    launch_error = 0;
    assert(!start() && held_owner);
    assert(!emu_core_acquire(EMU_CORE_NEO));
    held_owner->release(held_owner->ctx);
    held_owner = 0;
    assert(emu_core_acquire(EMU_CORE_GBC));
    emu_core_release(EMU_CORE_GBC);
    assert(!critical_depth);
    puts("KPA Neo Geo arena ownership and competing-worker exclusion passed");
    return 0;
}
