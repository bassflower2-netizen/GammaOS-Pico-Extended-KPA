/* SPDX-License-Identifier: GPL-2.0-or-later; original SH-2 fixture, no BIOS/ROM. */
#define _POSIX_C_SOURCE 200112L
#include "lk_api.h"
#include "cart_capture_test.h"
#include "service_capture_test.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const struct saturn_lk_api *api;
struct caller {unsigned videos,audio,pads,ticks,writes;int fail;uint8_t *saved;};
static void guarded(void)
{
    uint32_t value;
    assert(api->retained()&&api->seed(7)==-1);
    assert(api->begin(0,0,(const void *)(uintptr_t)1)==-2);
    assert(api->frame()==-2&&api->reset()==-2&&api->end()==-2&&api->end_discard_backup()==-2);
    assert(api->backup_dirty()==-2&&api->backup_flush()==-2&&api->backup_copy(0,0)==-2);
    assert(api->read32(0,&value)==-2);
    assert(api->capture_size()==-2&&api->capture(0,0)==-2);
    assert(api->measure_media()==-2&&api->restore_capture(0,0)==-2);
    assert(saturn_lk_get_api(SATURN_LK_VERSION,sizeof *api)==api);
}
static void video(void *context,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{struct caller *s=context;assert(p&&w>=320&&h>=224&&pitch==(size_t)w*2u);++s->videos;guarded();}
static size_t audio(void *context,const int16_t *p,size_t n)
{struct caller *s=context;assert(p&&n&&n<=4096);s->audio+=(unsigned)n;guarded();return n;}
static int ticks(void *context,uint64_t *out)
{struct caller *s=context;*out=1000u*(++s->ticks);guarded();return 0;}
static int pads(void *context,uint16_t out[2])
{struct caller *s=context;++s->pads;out[0]=1;out[1]=0x1000;guarded();return 0;}
static int save(void *context,const uint8_t *p,size_t n)
{struct caller *s=context;assert(p&&n==api->backup_bytes);++s->writes;guarded();if(s->fail)return -1;memcpy(s->saved,p,n);return 0;}
static void reject(void *memory,size_t bytes,const struct saturn_lk_config *cfg)
{assert(api->begin(memory,bytes,cfg)==-1&&!api->retained());}
int main(void)
{
    assert(!saturn_lk_get_api(0,sizeof *api)&&!saturn_lk_get_api(1,sizeof *api)&&!saturn_lk_get_api(3,sizeof *api));
    assert(!saturn_lk_get_api(SATURN_LK_VERSION,0)&&!saturn_lk_get_api(SATURN_LK_VERSION,sizeof *api-1)&&!saturn_lk_get_api(SATURN_LK_VERSION,sizeof *api+1));
    assert(!saturn_lk_get_api(SATURN_LK_VERSION,sizeof *api-sizeof api->restore_capture-sizeof api->measure_media));
    api=saturn_lk_get_api(SATURN_LK_VERSION,sizeof *api);assert(api);
    assert(api->magic==SATURN_LK_MAGIC&&api->version==SATURN_LK_VERSION&&api->size==sizeof *api);
    assert(api->pointer_bits==8*sizeof(void *)&&api->config_bytes==sizeof(struct saturn_lk_config));
    assert(api->capabilities==SATURN_LK_CAPABILITIES&&api->arena_min==64u*1024u*1024u&&api->arena_max==256u*1024u*1024u);
    assert(api->arena_alignment==32&&api->backup_bytes==65536);
    assert(api->fat_volume_bytes==sizeof(fat_vol)&&api->cd_selection_bytes==sizeof(struct saturn_fat_cd)&&api->bios_selection_bytes==sizeof(struct saturn_bios));
    assert(api->seed&&api->begin&&api->frame&&api->end&&api->retained&&api->backup_dirty&&api->backup_copy&&api->backup_flush&&api->end_discard_backup&&api->cd_open&&api->bios_open&&api->bootstrap&&api->read32&&api->cd_read&&api->cd_audio&&api->reset&&api->capture_size&&api->capture&&api->measure_media&&api->restore_capture);
    void *allocation=0;size_t bytes=api->arena_min;
    assert(!posix_memalign(&allocation,32,bytes+64));uint8_t *memory=(uint8_t *)allocation+32;
    memset(allocation,0xa5,32);memset(memory+bytes,0xa5,32);
    struct saturn_lk_config cfg={.size=sizeof cfg,.version=SATURN_LK_VERSION,.pointer_bits=8*sizeof(void *),.flags=SATURN_LK_BOOTSTRAP};
    reject(memory,bytes,&cfg);assert(api->seed(0)==-1&&!api->seed(0x71a4c305)&&api->seed(9)==-1);
    reject(0,bytes,&cfg);reject(memory+1,bytes,&cfg);reject(memory,bytes-1,&cfg);reject(memory,api->arena_max+1u,&cfg);
    reject(memory,bytes,0);reject(memory,bytes,(const void *)(uintptr_t)1);reject(memory,bytes,(const void *)memory);
    cfg.size--;reject(memory,bytes,&cfg);cfg.size++;
    cfg.version++;reject(memory,bytes,&cfg);cfg.version--;
    cfg.pointer_bits^=32;reject(memory,bytes,&cfg);cfg.pointer_bits^=32;
    cfg.flags|=4;reject(memory,bytes,&cfg);cfg.flags&=~4u;
    for(unsigned i=0;i<4;i++){cfg.reserved[i]=1;reject(memory,bytes,&cfg);cfg.reserved[i]=0;}
    cfg.flags=0;reject(memory,bytes,&cfg);cfg.flags=SATURN_LK_BOOTSTRAP;
    struct saturn_fat_cd cd;struct saturn_bios bios;
    assert(api->cd_open(0,"/test.iso",&cd)<0&&api->bios_open(0,"/test.bin",&bios)<0);
    uint8_t *seed=malloc(api->backup_bytes),*copy=malloc(api->backup_bytes),*saved=malloc(api->backup_bytes);assert(seed&&copy&&saved);
    const uint8_t loop[]={0xd1,0x03,0xe0,0x00,0x70,0x01,0x21,0x02,0xaf,0xfc,0x00,0x09,0x00,0x09,0x00,0x09,0x06,0x00,0x80,0x00};
    const uint8_t backup[]={0xd1,0x03,0xe0,0x5a,0x21,0x00,0xaf,0xfe,0x00,0x09,0x00,0x09,0x00,0x09,0x00,0x09,0x00,0x18,0x00,0x00};
    for(unsigned pal=0;pal<2;pal++)for(unsigned cart=0;cart<3;cart++) {
        struct caller s={.saved=saved};for(unsigned i=0;i<api->backup_bytes;i++)seed[i]=(uint8_t)(i*31u+17u);
        memcpy(saved,seed,api->backup_bytes);
        cfg=(struct saturn_lk_config){.size=sizeof cfg,.version=SATURN_LK_VERSION,.pointer_bits=8*sizeof(void *),.flags=SATURN_LK_BOOTSTRAP|(pal?SATURN_LK_PAL:0),
            .context=&s,.video=video,.audio=audio,.rtc_unix_seconds=951868799,.monotonic_us=ticks,.pad_ports=3,.digital_input=pads,
            .backup_ram=seed,.backup_bytes=api->backup_bytes,.save_backup=save,.cart_ram_mib=cart==2?4:cart,.noise_seed=0x55667788};
        assert(!api->begin(memory,bytes,&cfg)&&api->retained());
        assert(api->reset()==-1); /* Synthetic bootstrap cannot promise BIOS reset. */
        memset(&cfg,0,sizeof cfg);memset(seed,0,api->backup_bytes);
        assert(!api->backup_copy(copy,api->backup_bytes)&&!memcmp(copy,saved,api->backup_bytes)&&!api->backup_dirty());
        uint8_t program[128];size_t program_bytes=cart_program(program,loop,sizeof loop);
        assert(!api->bootstrap(0,program,program_bytes,0x06001000,0x06001000));
        assert(!api->bootstrap(1,backup,sizeof backup,0x06002000,0x06002000));
        assert(!api->frame()&&s.videos&&s.audio&&s.pads==1&&s.ticks==2);
        uint32_t before,after;assert(!api->read32(0x06008000,&before)&&before);
        assert(!api->frame()&&!api->read32(0x06008000,&after)&&after>before&&s.pads==2&&s.ticks==3);
        /* Export actual serializers without frontend I/O or advancing
         * time; exercise trusted same-build restore through the exact ABI. */
        assert(!api->backup_copy(seed,api->backup_bytes));int dirty=api->backup_dirty();
        int count=api->capture_size();assert(count>2*1024*1024&&count<=16*1024*1024);
        uint8_t *capture=malloc((size_t)count+2),*again=malloc((size_t)count);assert(capture&&again);
        memset(capture,0xa5,(size_t)count+2);struct caller snapshot=s;
        assert(api->capture(capture+1,(size_t)count-1)==-1);
        for(int i=0;i<count+2;i++)assert(capture[i]==0xa5);
        assert(api->capture(memory,(size_t)count)==-1&&api->capture(0,1)==-1);
        assert(api->capture(capture+1,(size_t)count)==count&&api->capture_size()==count);
        assert(api->capture(again,(size_t)count)==count&&!memcmp(capture+1,again,(size_t)count));
        assert(capture[0]==0xa5&&capture[count+1]==0xa5&&!memcmp(capture+1,"SATCAP04",8));
        const char *ids[]={"IDNT","CART","CS2 ","MSH2","SSH2","SCSP","SCU ","SMPC","VDP1","VDP2","CRAM","ORTC","OTIM","ONOI","OPAD","OSYS","OVID","OTIT","OAUD","OM68","OCD2","ODSP","WRAM","ICRC"};
        size_t cursor=16;
        for(unsigned i=0;i<sizeof ids/sizeof *ids;i++) {
            uint32_t version,length;assert(cursor+12u<=(size_t)count);
            assert(!memcmp(capture+1+cursor,ids[i],4));
            memcpy(&version,capture+1+cursor+4,4);memcpy(&length,capture+1+cursor+8,4);
            assert(version&&length<=(size_t)count-cursor-12);
            if(!memcmp(ids[i],"WRAM",4))assert(length==api->backup_bytes+2u*1024u*1024u&&!memcmp(capture+1+cursor+12,seed,api->backup_bytes));
            cursor+=12u+length;
        }
        assert(cursor==(size_t)count);
        cart_capture(capture+1,(size_t)count,cart==2?4:cart);
        service_capture(capture+1,(size_t)count,951868799u,2u*(pal?1200u:1001u),(uint64_t)s.ticks*1000u,0,1,3,1);
        assert(!memcmp(&snapshot,&s,sizeof s)&&!api->read32(0x06008000,&before)&&before==after);
        assert(!api->backup_copy(copy,api->backup_bytes)&&!memcmp(copy,seed,api->backup_bytes)&&api->backup_dirty()==dirty);
        assert(!api->measure_media()); /* no media */
        assert(!api->frame()&&!api->read32(0x06008000,&before)&&before>after);
        uint32_t next=before;struct caller later=s;
        assert(api->restore_capture(memory,(size_t)count)==-1);
        assert(api->restore_capture(capture+1,(size_t)count-1)==-1);
        capture[count]^=1;assert(api->restore_capture(capture+1,(size_t)count)==-1);capture[count]^=1;
        assert(!memcmp(&later,&s,sizeof s));
        assert(!api->read32(0x06008000,&before)&&before==next);
        assert(!api->restore_capture(capture+1,(size_t)count));
        assert(!memcmp(&later,&s,sizeof s)&&!api->read32(0x06008000,&before)&&before==after);
        assert(!api->frame()&&!api->read32(0x06008000,&before)&&before==next);
        free(capture);free(again);
        /* Slave SH-2 may remain asleep; bootstrap master to exercise backup bus. */
        assert(!api->end_discard_backup()&&!api->retained());
        cfg=(struct saturn_lk_config){.size=sizeof cfg,.version=SATURN_LK_VERSION,.pointer_bits=8*sizeof(void *),.flags=SATURN_LK_BOOTSTRAP|(pal?SATURN_LK_PAL:0),.context=&s,.save_backup=save};
        assert(!api->begin(memory,bytes,&cfg)&&!api->bootstrap(0,backup,sizeof backup,0x06001000,0x06001000)&&!api->frame()&&api->backup_dirty()==1);
        /* NULL clock/input bindings exercise owned virtual time and unplugged
         * port bytes through the very same closed/flat public API. */
        int virtual_bytes=api->capture_size();assert(virtual_bytes>0);
        uint8_t *virtual_state=malloc((size_t)virtual_bytes);assert(virtual_state);
        assert(api->capture(virtual_state,(size_t)virtual_bytes)==virtual_bytes);
        service_capture(virtual_state,(size_t)virtual_bytes,0,pal?1200u:1001u,pal?20000u:16683u,pal?0u:1u,0,0,0);
        free(virtual_state);
        s.fail=1;assert(api->backup_flush()==-5&&api->end()==-5&&api->retained()&&api->backup_dirty()==1);
        s.fail=0;assert(!api->backup_flush()&&!api->backup_dirty()&&s.writes==3&&saved[1]==0x5a);
        assert(!api->end()&&!api->retained());
        for(unsigned i=0;i<32;i++)assert(((uint8_t *)allocation)[i]==0xa5&&memory[bytes+i]==0xa5);
    }
    free(seed);free(copy);free(saved);free(allocation);
    puts("Saturn public LK ABI exact descriptor/config, one-time seed, rejection, guarded callbacks, copied config/backup, real PAL/NTSC SH-2, pads/clocks/AV, RAM carts and failed-save retention/retry passed");return 0;
}
