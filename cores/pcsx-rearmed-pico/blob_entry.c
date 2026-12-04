/* SPDX-License-Identifier: GPL-2.0-or-later; actual machine overlay boundary. */
#include "ps1_blob_abi.h"
#include "blob_runtime.h"
#include "pcsx_memory.h"
#include "pcsx_machine.h"
#include "pcsx_bios.h"
#include "pcsx_spu.h"
#include "pcsx_gpu.h"
#include "pcsx_io.h"
#include "pcsx_runtime.h"
#include "pcsx_exe.h"
#include "pcsx_cd.h"
#include "r3000a.h"
#include "psxinterpreter.h"
#include "psxcounters.h"
#include <string.h>
static int ready, opened, busy, failed;
static unsigned notices;
static struct ps1_blob_av av;
static struct ps1_blob_memory memory;
#ifdef PCSX_BLOB_NEWLIB
static struct ps1_blob_host host;
extern void __libc_init_array(void);
typedef char arm32_abi[(sizeof(void *) == 4 && sizeof(struct ps1_blob_exports) == 36 && sizeof(struct ps1_blob_host) == 24) ? 1 : -1];
int fat_wr_put(fat_vol *v, const char *d, const char *n, const void *p, uint32_t bytes)
{ return ready && host.put ? host.put(v, d, n, p, bytes) : -1; }
int fat_wr_mkpath(fat_vol *v, const char *p)
{ return ready && host.mkpath ? host.mkpath(v, p) : -1; }
#endif
static int overlap(const void *a, size_t n, const void *b, size_t m)
{ uintptr_t x = (uintptr_t)a, y = (uintptr_t)b; return n && m && (x <= y ? y - x < n : x - y < m); }
static int external(const void *p, size_t n)
{
    return p && n <= UINTPTR_MAX - (uintptr_t)p &&
        !overlap(p, n, (void *)(uintptr_t)PS1_BLOB_VMA, PS1_BLOB_SLOT_BYTES) &&
        !ps1_blob_heap_overlaps(p, n) && (!opened ||
        (!overlap(p,n,memory.cpu,pcsx_pico_memory_bytes()) && !overlap(p,n,memory.spu,pcsx_pico_spu_bytes()) &&
         !overlap(p,n,memory.gpu,pcsx_pico_gpu_bytes()) && !overlap(p,n,memory.font,pcsx_pico_bios_bytes())));
}
static int32_t requirements(struct ps1_blob_requirements *r)
{
    if (busy) return PS1_BLOB_BUSY;
    if (!external(r, sizeof(*r)) || r->size != sizeof(*r)) return PS1_BLOB_ARGUMENT;
    *r = (struct ps1_blob_requirements){sizeof(*r), pcsx_pico_memory_bytes(), pcsx_pico_spu_bytes(),
        pcsx_pico_gpu_bytes(), pcsx_pico_bios_bytes(), 65536};
    return 0;
}
static int32_t init(void *heap, uint32_t n, const struct ps1_blob_host *h)
{
    if (busy || ready) return PS1_BLOB_BUSY;
    if (!external(heap,n) || !external(h,sizeof(*h)) || h->size != sizeof(*h) || !h->fatal ||
        overlap(heap,n,h,sizeof(*h)) || (h->context && overlap(heap,n,h->context,1))) return PS1_BLOB_ARGUMENT;
    if (ps1_blob_heap_bind(heap,n,h)) return PS1_BLOB_ARGUMENT;
#ifdef PCSX_BLOB_NEWLIB
    host = *h;
    __libc_init_array();
#endif
    ready = 1; return 0;
}
static void frame_notice(void *ctx, unsigned frame, unsigned cycle) { (void)ctx; (void)frame; (void)cycle; notices++; }
static void video(void *ctx, const struct pcsx_pico_frame *f)
{
    (void)ctx;
    struct ps1_blob_frame view = {f->pixels,f->available,f->stride_bytes,f->bgr24,f->x,f->y,f->w,f->h,f->output_w,f->output_h};
    av.video(av.context,&view);
}
static void audio(void *ctx, const int16_t *p, unsigned n) { (void)ctx; av.audio(av.context,p,n); }
static int32_t close_machine(uint32_t discard)
{
    if (busy) return PS1_BLOB_BUSY;
    if (discard > 1) return PS1_BLOB_ARGUMENT;
    if (!opened) return 0;
    busy = 1;
    int rc = pcsx_pico_machine_close(discard);
    if (!rc) { opened = failed = 0; memset(&av,0,sizeof(av)); memset(&memory,0,sizeof(memory)); }
    busy = 0;
    return rc ? PS1_BLOB_ENGINE : 0;
}
static int32_t open_machine(void *volume, const char *path, const struct ps1_blob_memory *m,
    const struct ps1_blob_av *cb, uint32_t region, uint32_t fractional, int selected_cd)
{
    char name[512]; fat_file file;
    if (busy || opened) return PS1_BLOB_BUSY;
    if (!ready || region > 1 || fractional > 1 || !external(m,sizeof(*m)) || m->size != sizeof(*m) ||
        !external(cb,sizeof(*cb)) || cb->size != sizeof(*cb) || !cb->video || !cb->audio ||
        !external(volume,sizeof(fat_vol)) || !((fat_vol *)volume)->mounted || !external(path,1) || path[0] != '/') return PS1_BLOB_ARGUMENT;
    unsigned len = 0; while (len < sizeof(name) && path[len]) { name[len] = path[len]; len++; }
    if (len == sizeof(name)) return PS1_BLOB_ARGUMENT;
    name[len] = 0;
    void *areas[] = {m->cpu,m->spu,m->gpu,m->font};
    size_t need[] = {pcsx_pico_memory_bytes(),pcsx_pico_spu_bytes(),pcsx_pico_gpu_bytes(),pcsx_pico_bios_bytes()};
    uint32_t have[] = {m->cpu_bytes,m->spu_bytes,m->gpu_bytes,m->font_bytes};
    const unsigned align[] = {63,15,63,15};
    for (unsigned i=0;i<4;i++) {
        if (!external(areas[i],need[i]) || have[i]<need[i] || ((uintptr_t)areas[i]&align[i]) ||
            overlap(areas[i],need[i],volume,sizeof(fat_vol)) || overlap(areas[i],need[i],m,sizeof(*m)) ||
            overlap(areas[i],need[i],cb,sizeof(*cb)) || (cb->context && overlap(areas[i],need[i],cb->context,1))) return PS1_BLOB_ARGUMENT;
        for (unsigned j=0;j<i;j++) if (overlap(areas[i],need[i],areas[j],need[j])) return PS1_BLOB_ARGUMENT;
    }
    if (pcsx_pico_memory_state()!=PCSX_MEMORY_CLOSED) return PS1_BLOB_BUSY;
    busy=1;
    if (fat_open(volume,name,&file)) { busy=0; return PS1_BLOB_ARGUMENT; }
    av=*cb; memory=*m;
    int rc=pcsx_pico_memory_open(m->cpu,m->cpu_bytes);
    if (!rc) rc=pcsx_pico_bios_prepare(m->font,m->font_bytes,region,fractional);
    if (!rc) rc=pcsx_pico_spu_open(m->spu,m->spu_bytes,audio,NULL);
    if (!rc) rc=pcsx_pico_gpu_open(m->gpu,m->gpu_bytes,video,NULL);
    if (!rc) rc=pcsx_pico_io_open(NULL,NULL,PCSX_CARD_BYTES,0);
    if (!rc) rc=pcsx_pico_runtime_open(frame_notice,NULL,NULL);
    if (!rc && selected_cd) rc=pcsx_pico_cd_open_path(volume,name);
    if (!rc) rc=pcsx_pico_bios_boot_state();
    if (!rc && selected_cd) {
        rc=pcsx_pico_cd_boot_begin();
        if (!rc) {
            /* Execute the real reset-vector HLE trap. It loads SYSTEM.CNF's
             * EXE through the selected ISO, then publishes guest PC/GP/SP.
             * A partial load must close cold, never reach frame execution. */
            psxInt.ExecuteBlock(&psxRegs,EXEC_CALLER_OTHER);
            if (pcsx_pico_cd_boot_status()!=PCSX_CD_BOOT_COMPLETE || pcsx_pico_cd_boot_error() ||
                psxRegs.stop || pcsx_pico_runtime_error()) rc=1;
        }
    } else if (!rc) rc=pcsx_pico_load_exe(&file);
    psxRegs.stop=1;
    if (rc) {
        int cleanup=pcsx_pico_machine_close(1);
        opened=cleanup!=0; failed=opened;
        if (!opened) { memset(&av,0,sizeof(av)); memset(&memory,0,sizeof(memory)); }
        busy=0; return PS1_BLOB_ENGINE;
    }
    opened=1; failed=0; busy=0; return 0;
}
static int32_t open_exe(void *volume, const char *path, const struct ps1_blob_memory *m,
    const struct ps1_blob_av *cb, uint32_t region, uint32_t fractional)
{ return open_machine(volume,path,m,cb,region,fractional,0); }
static int32_t open_cd(void *volume, const char *path, const struct ps1_blob_memory *m,
    const struct ps1_blob_av *cb, uint32_t region, uint32_t fractional)
{ return open_machine(volume,path,m,cb,region,fractional,1); }
static int32_t frame(uint16_t a, uint16_t b)
{
    if (busy) return PS1_BLOB_BUSY;
    if (!opened || failed) return PS1_BLOB_ARGUMENT;
    busy=1;
    int rc=pcsx_pico_pad_set(0,a,1) || pcsx_pico_pad_set(1,b,1);
    unsigned first=notices;
    psxRegs.stop=0;
    for (unsigned i=0;!rc && i<1000000 && notices==first && !psxRegs.stop;i++)
        psxInt.ExecuteBlock(&psxRegs,EXEC_CALLER_OTHER);
    if (notices==first || psxRegs.stop || pcsx_pico_runtime_error()) rc=1;
    psxRegs.stop=1;
    int sound_rc=0, video_rc=0;
    if (!rc) { sound_rc=pcsx_pico_spu_flush(psxRegs.cycle); if (!sound_rc) video_rc=pcsx_pico_gpu_present(); if(sound_rc||video_rc)rc=1; }
    failed=rc!=0; busy=0;
    return rc ? PS1_BLOB_ENGINE : 0;
}
static const struct ps1_blob_exports api={PS1_BLOB_MAGIC,PS1_BLOB_VERSION,sizeof(api),requirements,init,open_exe,frame,close_machine,open_cd};
const struct ps1_blob_exports *ps1_blob_entry(void) { return &api; }
