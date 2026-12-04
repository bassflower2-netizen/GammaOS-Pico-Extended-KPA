/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "blob_media.h"
#include "blob_hash.h"
#include <string.h>
static int overlaps(const void *p,size_t n,const void *q,size_t m)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;
    return n && m && (a<=b?b-a<n:a-b<m);
}
static void number(Ps1BlobHash *h,uint32_t n)
{
    uint8_t bytes[4];for(unsigned i=0;i<4;i++)bytes[i]=(uint8_t)(n>>(8*i));
    ps1_blob_hash_update(h,bytes,sizeof bytes);
}
int ps1_blob_media_identity(fat_vol *v,const char *path,unsigned cd,uint8_t out[32],
                            int (*tick)(void *),void *context)
{
    struct ps1_media media;uint8_t bytes[4096];Ps1BlobHash h;
    size_t length=0;
    if(!v || !v->mounted || !path || !out || cd>1 ||
       (uintptr_t)out>UINTPTR_MAX-32u || overlaps(out,32,v,sizeof(*v)))return PS1_ISO_ARGUMENT;
    while(length<PS1_MEDIA_PATH_BYTES && path[length])length++;
    if(!length || length==PS1_MEDIA_PATH_BYTES || path[0]!='/' ||
       overlaps(out,32,path,length+1))return PS1_ISO_ARGUMENT;
    if(tick && tick(context))return PS1_ISO_IO;
    memset(&media,0,sizeof media);
    if(cd) {
        int rc=ps1_media_open_toc(v,path,&media);if(rc)return rc;
    } else {
        fat_file *f=&media.source[0].file;ps1_exe_info info;
        if(fat_open(v,path,f))return PS1_ISO_IO;
        if(f->size<PS1_EXE_HEADER_BYTES)return PS1_ISO_FORMAT;
        if(fat_read(f,0,bytes,PS1_EXE_HEADER_BYTES)!=PS1_EXE_HEADER_BYTES)return PS1_ISO_IO;
        if(ps1_exe_inspect(bytes,f->size,&info))return PS1_ISO_FORMAT;
        media.file_count=1;
    }
    uint32_t total=0;
    for(unsigned i=0;i<media.file_count;i++) {
        uint32_t n=media.source[i].file.size;
        if(!n || n>PS1_MEDIA_HASH_LIMIT-total)return PS1_ISO_UNSUPPORTED;
        total+=n;
    }
    static const uint8_t domain[]="PS1 media content v1";
    ps1_blob_hash_init(&h);ps1_blob_hash_update(&h,domain,sizeof domain);
    number(&h,cd);number(&h,media.file_count);number(&h,media.track_count);number(&h,media.sectors);
    for(unsigned i=0;i<media.file_count;i++) {
        number(&h,media.source[i].file.size);number(&h,media.source[i].source_bytes);
    }
    for(unsigned i=0;i<media.track_count;i++) {
        number(&h,media.track[i].start);number(&h,media.track[i].sectors);number(&h,media.track[i].mode);
        number(&h,media.track[i].file_index);number(&h,media.track[i].first_sector);
        number(&h,media.track[i].pregap);number(&h,media.track[i].stored_pregap);
    }
    for(unsigned i=0;i<media.file_count;i++) {
        fat_file *f=&media.source[i].file;
        for(uint32_t offset=0;offset<f->size;) {
            uint32_t n=f->size-offset;if(n>sizeof bytes)n=sizeof bytes;
            if(fat_read(f,offset,bytes,n)!=n)return PS1_ISO_IO;
            ps1_blob_hash_update(&h,bytes,n);offset+=n;
            if(tick && tick(context))return PS1_ISO_IO;
        }
    }
    memcpy(out,ps1_blob_hash_final(&h),32);return 0;
}
