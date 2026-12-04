/* Exercise the real platform mapper with synthetic boot maps and MMU calls.
 * Each scenario runs in a fresh process, matching a fresh power-on. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <platform/boot_mode.h>
#include <arch/arm/mmu.h>
#include "../../emu/ayaneo_rewind.h"

extern unsigned int ayaneo_rewind_segs(void);
extern unsigned int ayaneo_rewind_island(unsigned int, unsigned int *);
extern void *ayaneo_emu_stack(unsigned int, unsigned int);

BOOT_ARGUMENT boot;
BOOT_ARGUMENT *g_boot_arg = &boot;
static unsigned int maps;
static int reject_map;

int arch_mmu_map(uint64_t physical, vaddr_t virtual_address,
                 unsigned int flags, unsigned int size)
{
    (void)flags;
    assert(physical == virtual_address);
    assert(!(physical & (SECTION_SIZE - 1u)));
    assert(!(size & (SECTION_SIZE - 1u)));
    ++maps;
    return reject_map ? -1 : 0;
}
int arch_mmu_install_l2(uint32_t index, void *page)
{
    assert(index < 4u && page);
    return 0;
}
int arch_mmu_probe(vaddr_t address, uint64_t *first, uint64_t *second)
{
    (void)address;
    if (first) *first = 0;
    if (second) *second = 0;
    return 0;
}

static void block(unsigned int index, uint64_t start, uint64_t size)
{
    boot.mblock_info.mblock[index].start = start;
    boot.mblock_info.mblock[index].size = size;
    boot.mblock_info.mblock_num = index + 1;
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    unsigned int bytes = 99;
    void *arena;
    if (!strcmp(argv[1], "small")) {
        block(0, 0x70000000u, 0x14000000u);
        assert(!ayaneo_neo_arena_reserve(&bytes) && !bytes);
        assert(ayaneo_rewind_region() == 0x12000000u);
    } else if (!strcmp(argv[1], "failed-map")) {
        block(0, 0x70000000u, 0x20000000u);
        reject_map = 1;
        assert(!ayaneo_neo_arena_reserve(&bytes) && !bytes);
        assert(!ayaneo_rewind_region());
    } else if (!strcmp(argv[1], "late")) {
        block(0, 0x70000000u, 0x20000000u);
        unsigned int region = ayaneo_rewind_map();
        assert(region == 0x1e000000u);
        assert(!ayaneo_neo_arena_reserve(&bytes) && !bytes);
        assert(ayaneo_rewind_region() == region);
    } else if (!strcmp(argv[1], "reserved") || !strcmp(argv[1], "shared")) {
        /* Cross the fixed menu windows, radio DMA hole and 32-bit ceiling.
         * The above-4-GiB island must never be selected. */
        block(0, 0x56000000u, 0x50000000u);
        block(1, 0xb0000000u, 0x60000000u);
        block(2, 0x120000000ull, 0x40000000u);
        arena = !strcmp(argv[1], "shared") ? ayaneo_extended_arena_reserve(&bytes)
                                          : ayaneo_neo_arena_reserve(&bytes);
        assert(arena && bytes == 256u * 1024u * 1024u);
        uint64_t start = (uintptr_t)arena, end = start + bytes;
        assert(start >= 0x63600000u && end <= 0x100000000ull);
        assert(end <= 0xbe000000u || start >= 0xbf600000u);
        for (unsigned int i = 0; i < ayaneo_rewind_segs(); ++i) {
            unsigned int size;
            uint64_t base = ayaneo_rewind_island(i, &size);
            assert(end <= base || start >= base + size);
        }
        unsigned int map_count = maps;
        assert(ayaneo_neo_arena_reserve(&bytes) == arena);
        assert(ayaneo_extended_arena_reserve(&bytes) == arena);
        assert(bytes == 256u * 1024u * 1024u && maps == map_count);
        assert((uintptr_t)ayaneo_rewind_base() >= 0x63600000u);
        assert(ayaneo_rewind_region() > 0);
        assert(ayaneo_rewind_reset(2u * 1024u * 1024u) > 0);
        /* Seven existing core slots keep their exact addresses; PS1 fits the
         * eighth 256 KiB slot before the box-art import window at 0x60000000.
         * Exercise the real mapper, including unavailable/oversized slots. */
        for (unsigned int slot = 0; slot < 8; ++slot)
            assert((uintptr_t)ayaneo_emu_stack(slot, 262144) == 0x5fe00000u + slot * 262144u);
        assert(!ayaneo_emu_stack(8, 262144));
        assert(!ayaneo_emu_stack(7, 262145));
    } else {
        assert(!strcmp(argv[1], "ordinary"));
        block(0, 0x70000000u, 0x20000000u);
        assert(ayaneo_rewind_map() == 0x1e000000u);
        assert(ayaneo_rewind_phys() == 0x70000000u);
    }
    puts("Neo Geo/PS1 shared boot arena isolation passed");
    return 0;
}
