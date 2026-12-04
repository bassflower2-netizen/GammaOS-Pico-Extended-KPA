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
struct chain_cache { uint8_t bytes[512];uint32_t sector;unsigned valid; };
static int cluster_valid(const fat_vol *v,uint32_t cluster)
{
    uint32_t reserved=v->is_exfat?0xfffffff0u:(v->is_fat32?0x0ffffff0u:0xfff0u);
    return cluster>=2 && cluster<reserved && cluster-2<v->total_clusters;
}
static int chain_next(const fat_file *file,uint32_t cluster,struct chain_cache *cache,uint32_t *next)
{
    fat_vol *v=file->v;
    if(!cluster_valid(v,cluster))return PS1_ISO_IO;
    if(v->is_exfat && file->ex_nofat) {
        *next=cluster+1u;return cluster_valid(v,*next)?0:PS1_ISO_IO;
    }
    unsigned width=(v->is_exfat || v->is_fat32)?4u:2u;
    uint32_t index=cluster/(512u/width),offset=(cluster%(512u/width))*width;
    uint32_t start=v->is_exfat?v->ex_fat_lba:v->fat_start;
    uint32_t count=v->is_exfat?v->ex_fat_len:v->fat_sectors;
    if(index>=count || start>UINT32_MAX-index)return PS1_ISO_IO;
    uint32_t sector=start+index;
    if(!cache->valid || cache->sector!=sector) {
        if(v->rd(v->ctx,sector,1,cache->bytes)!=1)return PS1_ISO_IO;
        cache->sector=sector;cache->valid=1;
    }
    const uint8_t *p=cache->bytes+offset;
    uint32_t n=(uint32_t)p[0]|((uint32_t)p[1]<<8);
    if(width==4)n|=(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
    if(!v->is_exfat && v->is_fat32)n&=0x0fffffffu;
    if(!cluster_valid(v,n) || n==cluster)return PS1_ISO_IO;
    *next=n;return 0;
}
/* fat_read restarts at first_clus on each call. Rebase a PRIVATE descriptor at
 * the current cluster so each <=4 KiB call walks only its own window. Validate
 * and advance that window through a persistent cached chain cursor beforehand;
 * keep the shared FAT/file ABI and all other core readers unchanged. */
static int hash_source(const fat_file *file,Ps1BlobHash *hash,uint8_t bytes[4096],
                       int (*tick)(void *),void *context)
{
    fat_vol *v=file->v;struct chain_cache cache;memset(&cache,0,sizeof cache);
    uint32_t spc=v->is_exfat?v->ex_spc:v->sec_per_clus;
    if(!spc || spc>UINT32_MAX/512u || !cluster_valid(v,file->first_clus))return PS1_ISO_IO;
    uint32_t cbytes=spc*512u,cluster=file->first_clus,start=0;
    if((file->size-1u)/cbytes>=v->total_clusters)return PS1_ISO_IO;
    for(uint32_t offset=0;offset<file->size;) {
        uint32_t n=file->size-offset;if(n>4096u)n=4096u;
        uint32_t local=offset-start,end=offset+n;
        uint32_t hops=(local+n-(end==file->size?1u:0u))/cbytes,next=cluster;
        for(uint32_t i=0;i<hops;i++)if(chain_next(file,next,&cache,&next))return PS1_ISO_IO;
        fat_file window=*file;window.first_clus=cluster;window.size=file->size-start;
        if(fat_read(&window,local,bytes,n)!=n)return PS1_ISO_IO;
        ps1_blob_hash_update(hash,bytes,n);
        if(tick && tick(context))return PS1_ISO_IO;
        offset=end;cluster=next;start+=hops*cbytes;
    }
    return 0;
}
int ps1_blob_media_identity(fat_vol *v,const char *path,unsigned cd,uint8_t out[32],
                            int (*tick)(void *),void *context)
{
    struct ps1_media media;uint8_t bytes[4096];Ps1BlobHash h;
    size_t length=0;
    if(!v || !v->mounted || !v->rd || !path || !out || cd>1 ||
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
        int rc=hash_source(&media.source[i].file,&h,bytes,tick,context);if(rc)return rc;
    }
    memcpy(out,ps1_blob_hash_final(&h),32);return 0;
}
