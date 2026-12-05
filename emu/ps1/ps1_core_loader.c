/* SPDX-License-Identifier: GPL-2.0-or-later; exact ARM32 image/API admission. */
#include "ps1_core_loader.h"
static int check(fat_vol *v, uint32_t h[5])
{
    fat_file f;
    if (!v || !v->mounted) return CORE_FILE_NO_CARD;
    if (fat_open(v,CORE_PATH_PS1,&f)) return CORE_FILE_MISSING;
    if (f.size<20 || fat_read(&f,0,h,20)!=20 || h[0]!=PS1_BLOB_MAGIC || h[1]!=PS1_BLOB_VERSION) return CORE_FILE_HEADER;
    if (h[2]<20 || (h[2]&3u) || h[2]>=h[3] || h[3]!=f.size || h[4]<h[3] || h[4]>PS1_BLOB_SLOT_BYTES) return CORE_FILE_SIZE;
    return 0;
}
int ps1_core_check(fat_vol *v) { uint32_t h[5]; return check(v,h); }
static int code(uintptr_t p, uintptr_t end) { return p>=PS1_BLOB_VMA+20u && p<end && !(p&3u); }
const struct ps1_blob_exports *ps1_core_load(fat_vol *v, int *error)
{
    uint32_t h[5]; int e=check(v,h); const struct ps1_blob_exports *api=0;
    if (!e) {
        ps1_blob_entry_fn entry=(ps1_blob_entry_fn)core_file_load(v,CORE_PATH_PS1,PS1_BLOB_VMA,
            PS1_BLOB_SLOT_BYTES,PS1_BLOB_MAGIC,PS1_BLOB_VERSION,PS1_BLOB_VERSION,&e);
        if (entry) {
            uintptr_t end=PS1_BLOB_VMA+h[3];
            if ((uintptr_t)entry!=PS1_BLOB_VMA+h[2]) e=CORE_FILE_REJECTED;
            else {
                api=entry(); uintptr_t p=(uintptr_t)api;
                if (p<PS1_BLOB_VMA+20u || p>end-sizeof(*api) || (p&3u) || api->magic!=PS1_BLOB_MAGIC ||
                    api->version!=PS1_BLOB_VERSION || api->size!=sizeof(*api) || !code((uintptr_t)api->requirements,end) ||
                    !code((uintptr_t)api->init,end) || !code((uintptr_t)api->open_exe,end) ||
                    !code((uintptr_t)api->frame,end) || !code((uintptr_t)api->close,end) ||
                    !code((uintptr_t)api->open_cd,end) || !code((uintptr_t)api->card_dirty,end) ||
                    !code((uintptr_t)api->card_save,end) || !code((uintptr_t)api->snapshot_capture,end) ||
                    !code((uintptr_t)api->snapshot_restore,end) || !code((uintptr_t)api->snapshot_drop,end) ||
                    !code((uintptr_t)api->reset,end) || !code((uintptr_t)api->identity,end) ||
                    !code((uintptr_t)api->snapshot_export,end) || !code((uintptr_t)api->snapshot_import,end)) e=CORE_FILE_REJECTED;
            }
        }
    }
    if (error) *error=e;
    return !e ? api : 0;
}
