/* Test the real LK bridge with mocked platform services. */
#include "../../emu/neo/geo_lk_host.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static int reject,flushes,launches,ends,pending,rc,reenter_flush,reenter_launch,reenter_partition,partition_reentries;
volatile int g_genesis_aspect=7,g_genesis_filter=8;
volatile unsigned g_genesis_aspect_x1000=999;
void ayaneo_genesis_show_frame(const unsigned short *p,unsigned w,unsigned h,unsigned pitch){(void)p;(void)w;(void)h;(void)pitch;}
void ayaneo_snes_audio_submit(const short *p,unsigned n,unsigned r){(void)p;(void)n;(void)r;}
void ayaneo_menu_audio_silence(void){}
void ayaneo_gbc_audio_pause(int p){(void)p;}
void ayaneo_snes_rsz_restore(void){}
unsigned ayaneo_dsi_set_fps_milli(unsigned f){return f;}
unsigned ayaneo_dsi_default_vfp(void){return 0;}
void ayaneo_dsi_set_vfp(unsigned f){(void)f;}
int pico_clock_is_set(void){return 0;}
long long pico_clock_utc(void){return 0;}
static int begin(void);
static int owned(void);
static int legacy(void);
static int selected(void);
void card_writer_flush(void){
 ++flushes;
 if(reenter_flush){assert(begin()==-1);assert(owned()==-1);assert(legacy()==-1);assert(selected()==-1);}
}
int card_writer_pending(void){return pending;}
int fat_wr_put(fat_vol *v,const char *d,const char *n,const void *p,uint32_t z){(void)v;(void)d;(void)n;(void)p;(void)z;return -1;}
int fat_wr_mkpath(fat_vol *v,const char *p){(void)v;(void)p;return -1;}
int geo_session_partition_checked(void *a,uint32_t b,const struct geo_session_range *l,uint32_t n,struct geo_session_memory *m)
{(void)a;(void)b;(void)l;(void)n;(void)m;if(reenter_partition){++partition_reentries;assert(begin()==-1);assert(owned()==-1);assert(legacy()==-1);assert(selected()==-1);geo_lk_end();}return reject?-1:0;}
int geo_session_begin_selected_checked(fat_vol *v,const char *d,uint32_t cl,uint32_t sz,uint8_t ex,uint32_t mode,void *a,uint32_t b,const struct geo_session_range *l,uint32_t n,const struct geo_blob_host *h,const struct geo_session_output *o)
{(void)v;(void)d;(void)cl;(void)sz;(void)ex;(void)mode;(void)a;(void)b;(void)l;(void)n;assert(h&&o);++launches;if(reenter_launch){assert(begin()==-1);assert(owned()==-1);assert(legacy()==-1);assert(selected()==-1);}return rc;}
int geo_session_begin_arena(fat_vol *v,const char *p,uint32_t mode,void *a,uint32_t b,const struct geo_blob_host *h,const struct geo_session_output *o)
{(void)v;(void)p;(void)mode;(void)a;(void)b;assert(h&&o);++launches;if(reenter_launch){assert(begin()==-1);assert(owned()==-1);assert(legacy()==-1);assert(selected()==-1);}return rc;}
int geo_session_begin_selected(fat_vol *v,const char *d,uint32_t cl,uint32_t sz,uint8_t ex,uint32_t mode,void *a,uint32_t b,const struct geo_blob_host *h,const struct geo_session_output *o)
{(void)d;(void)cl;(void)sz;(void)ex;return geo_session_begin_arena(v,d,mode,a,b,h,o);}
int geo_session_timing(uint32_t *f,uint32_t *r){*f=59599;*r=55943;return 0;}
void geo_session_end(void){++ends;}
static int begin(void){return geo_lk_begin_selected_checked(NULL,"/roms/neo",2,512,0,1,NULL,0,NULL,0);}
static int legacy(void){return geo_lk_begin(NULL,"/roms/neo/test.neo",1,NULL,0);}
static int selected(void){return geo_lk_begin_selected(NULL,"/roms/neo",2,512,0,1,NULL,0);}
static int claims,releases,claim_fail;
static fat_vol card={.mounted=1};
static int owned(void);
static int claim(void *ctx,void **a,uint32_t *b,const struct geo_session_range **l,uint32_t *n)
{assert(ctx==&claims);++claims;assert(owned()==-1);assert(begin()==-1);assert(legacy()==-1);assert(selected()==-1);*a=NULL;*b=0;*l=NULL;*n=0;return claim_fail;}
static void release(void *ctx){assert(ctx==&claims&&g_genesis_aspect==7);++releases;assert(owned()==-1);assert(begin()==-1);assert(legacy()==-1);assert(selected()==-1);geo_lk_end();}
static int owned(void){
 const struct geo_lk_owner o={&claims,claim,release};
 return geo_lk_begin_owned(&card,"/roms/neo",2,4096,0,1,&o);
}
int main(void){
 reject=1;assert(begin()==-1&&!flushes&&!launches);
 reject=0;pending=1;assert(begin()==-1&&flushes==1&&!launches);
 pending=0;reenter_flush=1;rc=-6;assert(begin()==-6&&flushes==2&&launches==1&&g_genesis_aspect==7);
 reenter_flush=0;
 rc=0;reenter_launch=1;assert(!begin()&&flushes==3&&launches==2&&g_genesis_aspect==1);
 reenter_launch=0;
 assert(begin()==-1&&flushes==3&&launches==2);
 geo_lk_end();geo_lk_end();assert(ends==1&&g_genesis_aspect==7&&g_genesis_filter==8&&g_genesis_aspect_x1000==999);
 reenter_flush=1;reenter_launch=1;rc=-6;
 assert(legacy()==-6&&selected()==-6&&flushes==5&&launches==4);
 reenter_flush=0;reenter_launch=0;
 const struct geo_lk_owner owner={&claims,claim,release};
 assert(geo_lk_begin_owned(NULL,"/roms/neo",2,4096,0,1,&owner)==-1);
 card.mounted=0;
 assert(owned()==-1);
 card.mounted=1;
 assert(geo_lk_begin_owned(&card,"/roms/pce",2,4096,0,1,&owner)==-1);
 assert(geo_lk_begin_owned(&card,"/roms/neo",1,4096,0,1,&owner)==-1);
 assert(geo_lk_begin_owned(&card,"/roms/neo",2,4095,0,1,&owner)==-1);
 assert(geo_lk_begin_owned(&card,"/roms/neo",2,4096,2,1,&owner)==-1);
 assert(geo_lk_begin_owned(&card,"/roms/neo",2,4096,0,2,&owner)==-1);
 assert(claims==0&&releases==0&&flushes==5);
 claim_fail=1;assert(owned()==-1&&claims==1&&!releases);
 reenter_partition=1;
 claim_fail=0;reject=1;assert(owned()==-1&&claims==2&&releases==1);
 reject=0;rc=-6;assert(owned()==-6&&claims==3&&releases==2);
 rc=0;assert(!owned()&&claims==4&&releases==2);
 assert(partition_reentries==3);
 reenter_partition=0;
 assert(owned()==-1&&claims==4);
 geo_lk_end();geo_lk_end();assert(releases==3&&ends==2);
 puts("Neo Geo checked LK bridge lifecycle passed");return 0;
}
