/* Exercise the real platform mapper with synthetic boot maps and MMU calls.
 * Each scenario runs in a fresh process, matching a fresh power-on. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <platform/boot_mode.h>
#include <arch/arm/mmu.h>
#include "../../emu/ayaneo_rewind.h"
#include "../../emu/gba/emu_stack.h"

extern unsigned int ayaneo_rewind_segs(void);
extern unsigned int ayaneo_rewind_island(unsigned int, unsigned int *);
extern void *ayaneo_emu_stack(unsigned int, unsigned int);

BOOT_ARGUMENT boot;
BOOT_ARGUMENT *g_boot_arg = &boot;
static unsigned int maps;
static int reject_map;
static unsigned heap_threads,stack_threads;
static void *thread_stack;
static thread_t made_thread;
thread_t *thread_create(const char *n,thread_start_routine fn,void *arg,int priority,unsigned size)
{(void)n;(void)fn;(void)arg;(void)priority;(void)size;++heap_threads;return &made_thread;}
thread_t *thread_create_on_stack(const char *n,thread_start_routine fn,void *arg,int priority,void *stack,unsigned size)
{(void)n;(void)fn;(void)arg;(void)priority;assert(stack&&size==EMU_STACK_BYTES);++stack_threads;thread_stack=stack;return &made_thread;}
static int thread_entry(void *arg) {(void)arg;return 0;}
static void no_saturn(void)
{
    unsigned size=99,count=maps;
    assert(!ayaneo_saturn_stack_reserve(&size)&&!size&&maps==count);
    assert(!ayaneo_emu_stack(EMU_STACK_SATURN,EMU_STACK_BYTES));
    assert(!emu_thread_create("saturn_emu",thread_entry,0,1,EMU_STACK_SATURN,EMU_STACK_BYTES));
    assert(!heap_threads&&!stack_threads);
}
static void saturn_isolation(void *stack)
{
    assert(stack && !((uintptr_t)stack & (SECTION_SIZE-1u)));
    uint64_t start=(uintptr_t)stack,end=start+SECTION_SIZE;
    unsigned bytes=0;void *arena=ayaneo_extended_arena_reserve(&bytes);
    assert(arena&&bytes==0x10000000u&&start==(uintptr_t)arena+bytes);
    assert(start>=0x63600000u&&end<=0x100000000ull);
    assert(end<=0xbe000000u||start>=0xbf600000u);
    for(unsigned i=0;i<ayaneo_rewind_segs();i++) {
        unsigned size=0;uint64_t base=ayaneo_rewind_island(i,&size);
        assert(end<=base||start>=base+size);
    }
    unsigned count=maps;
    assert(ayaneo_saturn_stack_reserve(&bytes)==stack&&bytes==EMU_STACK_BYTES&&maps==count);
    assert(ayaneo_emu_stack(EMU_STACK_SATURN,EMU_STACK_BYTES)==stack&&maps==count);
    assert(!ayaneo_emu_stack(EMU_STACK_SATURN,0)&&!ayaneo_emu_stack(EMU_STACK_SATURN,EMU_STACK_BYTES+1));
    assert(!emu_thread_create("saturn_emu",thread_entry,0,1,EMU_STACK_SATURN,EMU_STACK_BYTES+1));
    assert(!heap_threads&&!stack_threads);
    assert(emu_thread_create("saturn_emu",thread_entry,0,1,EMU_STACK_SATURN,EMU_STACK_BYTES)==&made_thread);
    assert(!heap_threads&&stack_threads==1&&thread_stack==stack&&maps==count);
    for(unsigned slot=0;slot<8;slot++)assert((uintptr_t)ayaneo_emu_stack(slot,EMU_STACK_BYTES)==0x5fe00000u+slot*EMU_STACK_BYTES);
}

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
    if (!strcmp(argv[1],"saturn-small")) {
        block(0,0x70000000u,0x14000000u);
        assert(!ayaneo_saturn_stack_reserve(&bytes)&&!bytes);
        assert(ayaneo_rewind_region()==0x12000000u);no_saturn();
    } else if (!strcmp(argv[1],"saturn-failed-map")) {
        block(0,0x70000000u,0x20000000u);reject_map=1;
        assert(!ayaneo_saturn_stack_reserve(&bytes)&&!bytes);
        assert(!ayaneo_rewind_region());no_saturn();
    } else if (!strcmp(argv[1],"saturn-late")) {
        block(0,0x70000000u,0x20000000u);
        arena=ayaneo_extended_arena_reserve(&bytes);assert(arena&&bytes==0x10000000u);
        unsigned region=ayaneo_rewind_region(),count=maps;void *base=ayaneo_rewind_base();
        no_saturn();assert(ayaneo_rewind_region()==region&&ayaneo_rewind_base()==base&&maps==count);
        assert(ayaneo_extended_arena_reserve(&bytes)==arena&&bytes==0x10000000u);
    } else if (!strcmp(argv[1],"saturn-tight")) {
        /* Original exact threshold still admits Neo/PS1 and retains 128 MiB
         * rewind; it cannot afford Saturn's extra 2 MiB section. */
        block(0,0x70000000u,0x1a000000u);
        assert(!ayaneo_saturn_stack_reserve(&bytes)&&!bytes);no_saturn();
        assert((uintptr_t)ayaneo_extended_arena_reserve(&bytes)==0x70000000u&&bytes==0x10000000u);
        assert((uintptr_t)ayaneo_rewind_base()==0x80000000u&&ayaneo_rewind_region()==0x08000000u);
    } else if (!strcmp(argv[1],"saturn-edge")) {
        block(0,0x5fe00000u,0x200000u);block(1,0x70000000u,0x1a200000u);
        void *stack=ayaneo_saturn_stack_reserve(&bytes);assert(stack&&bytes==EMU_STACK_BYTES);
        saturn_isolation(stack);
        assert((uintptr_t)ayaneo_rewind_base()==0x80200000u&&ayaneo_rewind_region()==0x08000000u);
    } else if (!strcmp(argv[1],"saturn")) {
        block(0,0x56000000u,0x50000000u);block(1,0xb0000000u,0x60000000u);
        block(2,0x120000000ull,0x40000000u);
        void *stack=ayaneo_saturn_stack_reserve(&bytes);assert(stack&&bytes==EMU_STACK_BYTES);
        saturn_isolation(stack);assert(ayaneo_rewind_reset(2u*1024u*1024u)>0);
        assert(ayaneo_emu_stack(EMU_STACK_SATURN,EMU_STACK_BYTES)==stack);
    } else if (!strcmp(argv[1], "small")) {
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
        assert(!ayaneo_emu_stack(EMU_STACK_SATURN, 262144));
        assert(!ayaneo_emu_stack(7, 262145));
        no_saturn();
    } else {
        assert(!strcmp(argv[1], "ordinary"));
        block(0, 0x70000000u, 0x20000000u);
        assert(ayaneo_rewind_map() == 0x1e000000u);
        assert(ayaneo_rewind_phys() == 0x70000000u);
        no_saturn();
        /* Existing cores retain their historical heap fallback on a SKU
         * without the fixed window; only Saturn forbids that fallback. */
        assert(emu_thread_create("old_core",thread_entry,0,1,EMU_STACK_GBC,EMU_STACK_BYTES)==&made_thread);
        assert(heap_threads==1&&!stack_threads);
    }
    printf("Neo/PS1/Saturn boot arena, distinct permanent stack and thread-factory isolation passed: %s\n",argv[1]);
    return 0;
}
