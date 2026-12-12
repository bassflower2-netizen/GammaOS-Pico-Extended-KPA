/* SPDX-License-Identifier: GPL-2.0-or-later; shared deterministic KPA providers. */
#ifndef SATURN_KPA_OWNER_FIXTURE_H
#define SATURN_KPA_OWNER_FIXTURE_H
#include "../../emu/saturn/saturn_kpa_owner.h"
#include "../../emu/gba/emu_ownership.h"
#include "../../emu/gba/core_file.h"
#include "image_fat_fixture.h"
static unsigned reserves,syncs,cache_fail;
#ifndef SATURN_WORKER_TEST
static unsigned critical,critical_calls;
#else
#define critical saturn_test_critical_active()
#endif
static void *reservation;static unsigned reservation_bytes;
static size_t file_bytes;
static void (*additional_transition)(void);
#ifndef SATURN_WORKER_TEST
void enter_critical_section(void) {assert(!critical);critical=1;++critical_calls;}
void exit_critical_section(void) {assert(critical==1);critical=0;}
#endif
static void excluded(void)
{
    for(int id=EMU_CORE_GBA;id<EMU_CORE_COUNT;id++)assert(!emu_core_acquire((enum emu_core_id)id));
    assert(!emu_core_acquire(0)&&!emu_core_acquire(EMU_CORE_COUNT));
    emu_core_release(EMU_CORE_PS1);assert(!emu_core_acquire(EMU_CORE_NEO));
}
static void transition(void *context)
{
    (void)context;excluded();assert(!saturn_kpa_api());
    assert(saturn_kpa_load((fat_vol *)(uintptr_t)1,0)==-2&&saturn_kpa_release()==-2);
    struct saturn_kpa_memory memory;assert(saturn_kpa_memory(&memory)==-2);
    if(additional_transition)additional_transition();
}
void *ayaneo_extended_arena_reserve(unsigned *bytes)
{++reserves;transition(0);*bytes=reservation_bytes;return reservation;}
int saturn_test_real_sync(void *,uint32_t);
int core_file_sync_code(void *base,uint32_t bytes)
{
    ++syncs;transition(0);assert(base==reservation&&bytes&&bytes<=SATURN_KPA_IMAGE);
    all((uint8_t *)reservation+SATURN_KPA_IMAGE,file_bytes,0);
    return cache_fail?-1:saturn_test_real_sync(base,bytes);
}
static void available(void)
{
    assert(!critical&&!saturn_kpa_api());
    for(int id=EMU_CORE_GBA;id<EMU_CORE_COUNT;id++){assert(emu_core_acquire((enum emu_core_id)id));emu_core_release((enum emu_core_id)id);}
}
#endif
