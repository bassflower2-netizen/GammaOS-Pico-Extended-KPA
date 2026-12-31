/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "lk_api.h"
#include "engine.h"
#include <stdint.h>
static int overlap(const void *p,size_t n,const void *q,size_t m)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;
    return n>UINTPTR_MAX-a || m>UINTPTR_MAX-b || (a<b+m&&b<a+n);
}
static int begin(void *memory,size_t bytes,const struct saturn_lk_config *cfg)
{
    if(saturn_engine_retained())return SATURN_BUSY;
    if(!saturn_stack_ready() || !memory || ((uintptr_t)memory&31u) ||
       bytes<SATURN_ENGINE_ARENA_MIN || bytes>256u*1024u*1024u ||
       bytes>UINTPTR_MAX-(uintptr_t)memory || !cfg ||
       ((uintptr_t)cfg%__alignof__(*cfg)) || overlap(memory,bytes,cfg,sizeof *cfg))return SATURN_ARGUMENT;
    if(cfg->size!=sizeof *cfg || cfg->version!=SATURN_LK_VERSION ||
       cfg->pointer_bits!=sizeof(void *)*8u || (cfg->flags&~(SATURN_LK_PAL|SATURN_LK_BOOTSTRAP)))return SATURN_ARGUMENT;
    for(unsigned i=0;i<4;i++)if(cfg->reserved[i])return SATURN_ARGUMENT;
    struct saturn_engine_config native={
        .size=sizeof native,.pal=(cfg->flags&SATURN_LK_PAL)!=0,
        .bootstrap=(cfg->flags&SATURN_LK_BOOTSTRAP)!=0,
        .context=cfg->context,.video=cfg->video,.audio=cfg->audio,
        .cd=cfg->cd,.boot_rom=cfg->boot_rom,.rtc_unix_seconds=cfg->rtc_unix_seconds,
        .monotonic_us=cfg->monotonic_us,.pad_ports=cfg->pad_ports,.digital_input=cfg->digital_input,
        .backup_ram=cfg->backup_ram,.backup_bytes=cfg->backup_bytes,.save_backup=cfg->save_backup,
        .cart_ram_mib=cfg->cart_ram_mib,.noise_seed=cfg->noise_seed,.diagnostic=cfg->diagnostic
    };
    return saturn_engine_begin(memory,bytes,&native);
}
static const struct saturn_lk_api api={
    .magic=SATURN_LK_MAGIC,.version=SATURN_LK_VERSION,.size=sizeof api,
    .pointer_bits=sizeof(void *)*8u,.config_bytes=sizeof(struct saturn_lk_config),
    .capabilities=SATURN_LK_CAPABILITIES,.arena_min=SATURN_ENGINE_ARENA_MIN,
    .arena_max=256u*1024u*1024u,.arena_alignment=32,.backup_bytes=SATURN_BACKUP_BYTES,
    .fat_volume_bytes=sizeof(fat_vol),.cd_selection_bytes=sizeof(struct saturn_fat_cd),
    .bios_selection_bytes=sizeof(struct saturn_bios),
    .seed=saturn_stack_seed,.begin=begin,.frame=saturn_engine_frame,.end=saturn_engine_end,
    .retained=saturn_engine_retained,.backup_dirty=saturn_engine_backup_dirty,
    .backup_copy=saturn_engine_backup_copy,.backup_flush=saturn_engine_backup_flush,
    .end_discard_backup=saturn_engine_end_discard_backup,
    .cd_open=saturn_fat_cd_open,.bios_open=saturn_bios_open,
    .bootstrap=saturn_engine_bootstrap,.read32=saturn_engine_read32,
    .cd_read=saturn_engine_cd_read,.cd_audio=saturn_engine_cd_audio,.reset=saturn_engine_reset,
    .capture_size=saturn_engine_capture_size,.capture=saturn_engine_capture,
    .measure_media=saturn_engine_measure_media,.restore_capture=saturn_engine_restore_capture
};
/* The descriptor is obtained before the guard is seeded. This scalar-only
 * bootstrap query never invokes core code or callbacks. */
__attribute__((__no_stack_protector__,__visibility__("default")))
const struct saturn_lk_api *saturn_lk_get_api(uint32_t version,uint32_t bytes)
{return version==SATURN_LK_VERSION&&bytes==sizeof api?&api:0;}
