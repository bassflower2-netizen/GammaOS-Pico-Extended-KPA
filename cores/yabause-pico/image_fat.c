/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "image_fat.h"
#include <string.h>
static int span(const void *p,size_t n)
{return p && n<=((uintptr_t)-1)-(uintptr_t)p;}
static int apart(const void *p,size_t n,const void *q,size_t m)
{return (uintptr_t)p>=(uintptr_t)q+m || (uintptr_t)q>=(uintptr_t)p+n;}
static int path_copy(char out[256],const char *p)
{
    if(!span(p,256) || p[0]!='/')return -1;
    size_t n=0,start=1;while(n<256 && p[n])++n;
    if(n<2 || n==256)return -1;
    for(size_t i=1;i<=n;i++) {
        unsigned c=i==n?'/':(unsigned char)p[i];
        if(c=='/') {
            size_t bytes=i-start;
            if(!bytes || p[start]==' ' || p[i-1]==' ' ||
               (bytes==1 && p[start]=='.') || (bytes==2 && p[start]=='.' && p[start+1]=='.'))return -1;
            start=i+1;
        } else if(c<32 || c==127 || c==':' || c=='\\' || c=='"' ||
                  c=='*' || c=='?' || c=='<' || c=='>' || c=='|')return -1;
    }
    memcpy(out,p,n+1);return 0;
}
static int inside(const struct saturn_image *image,const void *p,size_t n)
{
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)image->base;
    return a>=b && a-b<=image->bytes && n<=image->bytes-(a-b);
}
static int descriptor(const struct saturn_image *image,const struct saturn_lk_api *api)
{
    if(!api || (uintptr_t)api%__alignof__(*api) || !inside(image,api,sizeof *api) ||
       api->magic!=SATURN_LK_MAGIC || api->version!=SATURN_LK_VERSION || api->size!=sizeof *api ||
       api->pointer_bits!=sizeof(void *)*8u || api->config_bytes!=sizeof(struct saturn_lk_config) ||
       api->capabilities!=SATURN_LK_CAPABILITIES || api->arena_min!=64u*1024u*1024u ||
       api->arena_max!=256u*1024u*1024u || api->arena_alignment!=32 || api->backup_bytes!=65536 ||
       api->fat_volume_bytes!=sizeof(fat_vol) || api->cd_selection_bytes!=sizeof(struct saturn_fat_cd) ||
       api->bios_selection_bytes!=sizeof(struct saturn_bios))return -1;
#define CHECK(name) if(!api->name || !inside(image,(const void *)(uintptr_t)api->name,1))return -1
    CHECK(seed);CHECK(begin);CHECK(frame);CHECK(end);CHECK(retained);CHECK(backup_dirty);
    CHECK(backup_copy);CHECK(backup_flush);CHECK(end_discard_backup);CHECK(cd_open);
    CHECK(bios_open);CHECK(bootstrap);CHECK(read32);CHECK(cd_read);CHECK(cd_audio);CHECK(reset);CHECK(capture_size);CHECK(capture);CHECK(measure_media);CHECK(restore_capture);
#undef CHECK
    return 0;
}
int saturn_image_fat_load(struct saturn_image_fat *state,const struct saturn_image_fat_request *request)
{
    if(!span(state,sizeof *state) || (uintptr_t)state%__alignof__(*state))return -1;
    if(state->phase)return -2;
    if(!span(request,sizeof *request) || (uintptr_t)request%__alignof__(*request) ||
       !apart(state,sizeof *state,request,sizeof *request))return -1;
    struct saturn_image_fat_request q=*request;char path[256];
    if(!span(q.executable,q.executable_bytes) || ((uintptr_t)q.executable&(SATURN_IMAGE_ALIGN-1u)) ||
       q.executable_bytes<32 || !span(q.staging,q.staging_bytes) || q.staging_bytes<64 ||
       !span(q.volume,sizeof *q.volume) || (uintptr_t)q.volume%__alignof__(*q.volume) || !q.sync)return -1;
    const void *p[]={state,request,q.volume,q.context};size_t n[]={sizeof *state,sizeof *request,sizeof *q.volume,1};
    if(!apart(q.executable,q.executable_bytes,q.staging,q.staging_bytes))return -1;
    for(unsigned i=0;i<4;i++)if(p[i] &&
       (!span(p[i],n[i]) || !apart(q.executable,q.executable_bytes,p[i],n[i]) ||
        !apart(q.staging,q.staging_bytes,p[i],n[i])))return -1;
    if(!apart(state,sizeof *state,q.volume,sizeof *q.volume) ||
       !apart(request,sizeof *request,q.volume,sizeof *q.volume) || !q.volume->mounted || !q.volume->rd)return -1;
    if(q.volume->ctx && (!span(q.volume->ctx,1) ||
       !apart(q.executable,q.executable_bytes,q.volume->ctx,1) ||
       !apart(q.staging,q.staging_bytes,q.volume->ctx,1)))return -1;
    if(q.volume->is_exfat)return -3;
    if(path_copy(path,q.path))return -1;
    if(!apart(q.executable,q.executable_bytes,q.path,strlen(path)+1) ||
       !apart(q.staging,q.staging_bytes,q.path,strlen(path)+1))return -1;
    state->phase=1;fat_file file;int result=-5;
    if(fat_open(q.volume,path,&file))goto done;
    if(file.size<64 || file.size>SATURN_IMAGE_MAX+64u+65536u*8u ||
       file.size>q.staging_bytes || file.first_clus<2 || file.first_clus-2u>=q.volume->total_clusters) {result=-3;goto done;}
    uint32_t got=fat_read(&file,0,q.staging,file.size);
    struct saturn_image image;
    result=got==file.size?saturn_image_load(q.executable,q.executable_bytes,q.staging,file.size,q.identity,&image):-5;
    memset(q.staging,0,file.size);
    if(result)goto done;
    result=-5;
    if(q.sync(q.context,image.base,image.bytes))goto clear;
    const struct saturn_lk_api *(*query)(uint32_t,uint32_t)=(const struct saturn_lk_api *(*)(uint32_t,uint32_t))image.query;
    const struct saturn_lk_api *api=query(SATURN_LK_VERSION,sizeof *api);
    result=-3;if(descriptor(&image,api))goto clear;
    *state=(struct saturn_image_fat){2,image,api};return 0;
clear:
    memset(image.base,0,image.bytes);
done:
    state->phase=0;return result;
}
const struct saturn_lk_api *saturn_image_fat_api(const struct saturn_image_fat *state)
{return span(state,sizeof *state) && !((uintptr_t)state%__alignof__(*state)) && state->phase==2?state->api:0;}
int saturn_image_fat_release(struct saturn_image_fat *state)
{
    if(!span(state,sizeof *state) || (uintptr_t)state%__alignof__(*state))return -1;
    if(state->phase==1)return -2;
    if(state->phase!=2 || !state->api)return -1;
    state->phase=1;
    if(state->api->retained()){state->phase=2;return -2;}
    memset(state,0,sizeof *state);return 0;
}
