/* Save storage is deliberately separate from the read-only ROM/BIOS descriptors. */
#include "sd_save.h"
#include "../../emu/gba/fat_wr.h"
#include <string.h>
static void hex8(char *out,uint32_t x)
{
    static const char digits[]="0123456789ABCDEF";
    for(int i=7;i>=0;i--){out[i]=digits[x&15u];x>>=4;}
}
int geo_sd_save_paths(uint64_t key,unsigned aes,int slot,char dir[32],char name[13])
{
    if(aes>1 || (slot!=GEO_SAVE_SUSPEND && (slot < -1 || slot>9)))return -1;
    strcpy(dir,slot==-1?"/saves/neo/":"/states/neo/");
    strcat(dir,aes?"AES/":"MVS/");
    size_t n=strlen(dir);
    hex8(dir+n,(uint32_t)(key>>32));dir[n+8]=0;
    hex8(name,(uint32_t)key);
    if(slot==GEO_SAVE_SUSPEND)memcpy(name+8,".SUS",5);
    else if(slot==-1)memcpy(name+8,".SAV",5);
    else{memcpy(name+8,".ST0",5);name[11]=(char)('0'+slot);}
    return 0;
}
int geo_sd_save_put(fat_vol *v,uint64_t key,unsigned aes,int slot,const void *buf,uint32_t len)
{
    char dir[32],name[13];
    if(!v || !v->mounted || !v->wr || !buf || !len || geo_sd_save_paths(key,aes,slot,dir,name))return -1;
    if(fat_wr_mkpath(v,dir) || fat_wr_put(v,dir,name,buf,len))return -3;
    return 0;
}
int geo_sd_save_get(fat_vol *v,uint64_t key,unsigned aes,int slot,void *buf,uint32_t len)
{
    char dir[32],name[13],path[48];fat_file f;
    if(!v || !v->mounted || !buf || !len || geo_sd_save_paths(key,aes,slot,dir,name))return -1;
    strcpy(path,dir);strcat(path,"/");strcat(path,name);
    if(fat_open(v,path,&f) || f.size!=len)return -2;
    /* Full exact-size read, no partial state accepted. */
    return fat_read(&f,0,buf,len)==len?0:-3;
}

/* Index records contain only bounded scalar values and the original full
 * cartridge path. They do not redirect the engine's native load operation. */
#define INDEX_BYTES 284u
static void put32(unsigned char *p,uint32_t n)
{ for(unsigned i=0;i<4;i++)p[i]=(unsigned char)(n>>(8*i)); }
static uint32_t get32(const unsigned char *p)
{ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static int cart_file(fat_vol *v,const char *path,unsigned aes,fat_file *f)
{
    if(!v||!v->mounted||!path||aes>1||strncmp(path,"/roms/neo/",10))return -1;
    unsigned n=0;
    while(n<=250u&&path[n])++n;
    if(n<15u||n>250u)return -1;
    for(unsigned i=10;i<n;i++)if(path[i]=='/'||path[i]=='\\'||path[i]==':')return -1;
    if(!fat_name_eq(path+n-4,".neo")||fat_open(v,path,f)||f->size<4096u||f->first_clus<2u)return -1;
    return 0;
}
static void index_name(uint32_t cluster,char name[13])
{ hex8(name,cluster);memcpy(name+8,".NGI",5); }
int geo_sd_index_put(fat_vol *v,const char *cart,unsigned aes,uint64_t key,uint32_t state_size)
{
    fat_file f;unsigned char record[INDEX_BYTES];char name[13];
    if(cart_file(v,cart,aes,&f)||!v->wr||!state_size||state_size>4u*1024u*1024u)return -1;
    memset(record,0,sizeof record);memcpy(record,"GNI1",4);
    put32(record+4,f.first_clus);put32(record+8,f.size);put32(record+12,f.ex_nofat);
    put32(record+16,(uint32_t)key);put32(record+20,(uint32_t)(key>>32));
    put32(record+24,state_size);strcpy((char *)record+28,cart);
    const char *dir=aes?"/states/neo/index/AES":"/states/neo/index/MVS";
    index_name(f.first_clus,name);
    return fat_wr_mkpath(v,dir)||fat_wr_put(v,dir,name,record,sizeof record)?-3:0;
}
int geo_sd_index_get(fat_vol *v,const char *cart,unsigned aes,struct geo_sd_index *out)
{
    fat_file f,index;char name[13],path[48];unsigned char record[INDEX_BYTES];
    if(!out||cart_file(v,cart,aes,&f))return -1;
    index_name(f.first_clus,name);
    strcpy(path,aes?"/states/neo/index/AES/":"/states/neo/index/MVS/");strcat(path,name);
    if(fat_open(v,path,&index)||index.size!=sizeof record||
       fat_read(&index,0,record,sizeof record)!=sizeof record)return -2;
    unsigned n=0;while(n<256u&&record[28+n])++n;
    if(n==256u||memcmp(record,"GNI1",4)||get32(record+4)!=f.first_clus||
       get32(record+8)!=f.size||get32(record+12)!=f.ex_nofat||
       !fat_name_eq((const char *)record+28,cart))return -2;
    struct geo_sd_index result;
    result.key=(uint64_t)get32(record+16)|((uint64_t)get32(record+20)<<32);
    result.state_size=get32(record+24);
    if(!result.state_size||result.state_size>4u*1024u*1024u)return -2;
    *out=result;return 0;
}
