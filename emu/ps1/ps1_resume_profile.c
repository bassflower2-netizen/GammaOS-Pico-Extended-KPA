/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ps1_resume_profile.h"
#include "../gba/fat_wr.h"
#include "../../cores/pcsx-rearmed-pico/ps1_blob_abi.h"
#include "../../cores/pcsx-rearmed-pico/blob_hash.h"
#include <string.h>
#define PROFILE_BYTES 96u
static void put(uint8_t *p,uint32_t n)
{ for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(n>>(8u*i)); }
static uint32_t word(const uint8_t *p)
{ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static void digest(const void *p,size_t n,uint8_t out[32])
{ Ps1BlobHash h;ps1_blob_hash_init(&h);ps1_blob_hash_update(&h,p,n);memcpy(out,ps1_blob_hash_final(&h),32); }
static int target(fat_vol *v,const char *path,char directory[96],uint8_t hash[32])
{
    static const char root[]="/saves/ps1/RESUME",hex[]="0123456789ABCDEF";
    if(!v || !v->mounted || !path || strncmp(path,"/roms/ps1/",10))return PS1_BLOB_ARGUMENT;
    unsigned n=10;
    for(;n<256 && path[n];n++)if(path[n]=='/' || path[n]=='\\')return PS1_BLOB_ARGUMENT;
    if(n==10 || n==256 || !strcmp(path+10,".") || !strcmp(path+10,".."))return PS1_BLOB_ARGUMENT;
    digest(path,n,hash);memcpy(directory,root,sizeof root);n=sizeof(root)-1;
    for(unsigned i=0;i<32;i++) {
        if(!(i&3u))directory[n++]='/';
        directory[n++]=hex[hash[i]>>4];directory[n++]=hex[hash[i]&15u];
    }
    directory[n]=0;return 0;
}
int ps1_resume_profile_read(fat_vol *v,const char *path,struct ps1_resume_profile *out)
{
    char directory[96],file_path[112];uint8_t key[32],record[PROFILE_BYTES],hash[32];
    if(!out)return PS1_BLOB_ARGUMENT;
    int rc=target(v,path,directory,key);if(rc)return rc;
    size_t n=strlen(directory);memcpy(file_path,directory,n);memcpy(file_path+n,"/PROFILE.DAT",13);
    fat_file file;
    if(fat_open(v,file_path,&file))return PS1_BLOB_IO;
    if(file.size!=PROFILE_BYTES)return PS1_BLOB_CHANGED;
    if(fat_read(&file,0,record,sizeof record)!=sizeof record)return PS1_BLOB_IO;
    if(memcmp(record,"PS1AUTO1",8) || word(record+8)!=PROFILE_BYTES ||
       word(record+12)!=PS1_BLOB_VERSION || word(record+16)>1 || word(record+20)>1 ||
       word(record+24)>3 || word(record+28) || memcmp(record+32,key,32))return PS1_BLOB_CHANGED;
    memcpy(hash,record+64,32);memset(record+64,0,32);digest(record,sizeof record,key);
    if(memcmp(hash,key,32))return PS1_BLOB_CHANGED;
    struct ps1_resume_profile profile={word(record+16),word(record+20),word(record+24)};
    *out=profile;return 0;
}
static int store(fat_vol *v,const char *path,const struct ps1_resume_profile *profile)
{
    char directory[96];uint8_t key[32],record[PROFILE_BYTES]={0},hash[32];
    int rc=target(v,path,directory,key);if(rc)return rc;
    if(profile) {
        if(profile->region>1 || profile->fractional>1 || profile->card_enabled>3)return PS1_BLOB_ARGUMENT;
        memcpy(record,"PS1AUTO1",8);put(record+8,PROFILE_BYTES);put(record+12,PS1_BLOB_VERSION);
        put(record+16,profile->region);put(record+20,profile->fractional);put(record+24,profile->card_enabled);
        memcpy(record+32,key,32);digest(record,sizeof record,hash);memcpy(record+64,hash,32);
    }
    return fat_wr_mkpath(v,directory) || fat_wr_put(v,directory,"PROFILE.DAT",record,sizeof record)?PS1_BLOB_IO:0;
}
int ps1_resume_profile_write(fat_vol *v,const char *path,const struct ps1_resume_profile *profile)
{ return profile?store(v,path,profile):PS1_BLOB_ARGUMENT; }
int ps1_resume_profile_clear(fat_vol *v,const char *path) { return store(v,path,0); }
