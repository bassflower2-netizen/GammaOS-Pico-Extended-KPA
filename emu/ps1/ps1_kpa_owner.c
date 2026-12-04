/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ps1_kpa_owner.h"
#include "../ayaneo_rewind.h"
#include "../gba/emu_ownership.h"
#include <platform/pico_bt.h>
/* All fixed firmware/menu/worker/scratch windows and radio DMA. The same
 * overlay is used by Neo Geo; only the common admission holder may load it.
 * The boot allocator also excludes every live rewind island from this arena. */
static const struct ps1_session_range live_ranges[]={
    {0x40000000u,PS1_BLOB_VMA-0x40000000u},
    {PS1_BLOB_VMA+PS1_BLOB_SLOT_BYTES,0x63600000u-(PS1_BLOB_VMA+PS1_BLOB_SLOT_BYTES)},
    {BT_EMI_PA,PICO_NET_MEM_END-BT_EMI_PA}
};
static int acquire(void *ctx, void **arena, uint32_t *bytes,
    const struct ps1_session_range **live, uint32_t *count)
{
    (void)ctx;
    if (!emu_core_acquire(EMU_CORE_PS1)) return -1;
    unsigned capacity=0; void *base=ayaneo_extended_arena_reserve(&capacity);
    if (!base) { emu_core_release(EMU_CORE_PS1); return -1; }
    *arena=base; *bytes=capacity; *live=live_ranges;
    *count=sizeof(live_ranges)/sizeof(live_ranges[0]); return 0;
}
static void release(void *ctx) { (void)ctx; emu_core_release(EMU_CORE_PS1); }
int ps1_kpa_begin(const struct ps1_session_request *request)
{
    static const struct ps1_session_owner owner={0,acquire,release};
    return ps1_session_begin_owned(request,&owner);
}
