/* ARM Linux runner ONLY. Execute the exact freestanding overlay with its own
 * newlib, using a real FAT image (initially mounted read-only). No Linux code enters the blob. */
#define _GNU_SOURCE
#include "../../emu/neo/geo_core_loader.h"
#include "../../emu/neo/geo_video.h"
#include "../../emu/neo/geo_session.h"
#include "sd_save.h"
#include "../../emu/gba/core_file.h"
#include "../../emu/gba/fat_wr.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <stdint.h>
#include <time.h>
static unsigned videos,audio_frames,reads,write_requests,sector_writes;
static uint16_t display[GEO_VIDEO_MAX_W*GEO_VIDEO_MAX_H];
static unsigned rd(void *ctx,uint32_t lba,uint32_t n,void *p)
{
    FILE *disk=ctx;
    ++reads;
    if(fseek(disk,(long)lba*512,SEEK_SET))return 0;
    return (unsigned)fread(p,512,n,disk);
}
static unsigned wr(void *ctx,uint32_t lba,uint32_t n,const void *p)
{
    FILE *disk=ctx;
    if(fseek(disk,(long)lba*512,SEEK_SET))return 0;
    unsigned done=(unsigned)fwrite(p,512,n,disk);
    sector_writes+=done;
    return done;
}
static int32_t log_out(void *ctx,int32_t fd,const void *p,uint32_t n)
{
    (void)ctx;
    if(fd!=1&&fd!=2)return -1;
    return (int32_t)fwrite(p,1,n,fd==1?stdout:stderr);
}
static int32_t clock_out(void *ctx,int64_t *sec,int32_t *us)
{
    (void)ctx;struct timespec t;
    if(clock_gettime(CLOCK_REALTIME,&t))return -1;
    *sec=t.tv_sec;*us=(int32_t)(t.tv_nsec/1000);return 0;
}
static void fatal(void *ctx,int32_t status)
{(void)ctx;fprintf(stderr,"Unexpected overlay fatal status %d\n",(int)status);exit(99);}
static int32_t put(void *v,const char *d,const char *n,const void *p,uint32_t len)
{++write_requests;return fat_wr_put(v,d,n,p,len);}
static int32_t mkpath(void *v,const char *p)
{++write_requests;return fat_wr_mkpath(v,p);}
static void video(const void *p,uint32_t w,uint32_t h,uint32_t pitch)
{assert(geo_video_rgb565(display,sizeof display/sizeof display[0],p,w,h,pitch)==(p?0:1));++videos;}
static uint32_t audio(const int16_t *p,uint32_t n)
{if(n)assert(p);audio_frames+=n;return n;}
static void av_log(const char *msg){fputs(msg,stderr);}
static unsigned present_count,submitted,submitted_rate;
static const uint16_t *expected_display=display;
static void present(const uint16_t *p,uint32_t w,uint32_t h)
{assert(p==expected_display&&w&&h&&w<=320&&h<=264);++present_count;}
static void submit(const int16_t *p,uint32_t n,uint32_t rate)
{assert(p&&n&&n<=4096);submitted+=n;submitted_rate=rate;}
int main(int argc,char **argv)
{
    assert(argc==2);
    const unsigned char colors[]={0,0,255,0,0,255,0,0,9,9,9,9,255,0,0,0,255,255,255,0,9,9,9,9};
    uint16_t pixels[5]={0,0,0,0,0x1234};
    assert(!geo_video_rgb565(pixels,4,colors,2,2,12));
    assert(pixels[0]==0xf800&&pixels[1]==0x07e0&&pixels[2]==0x001f&&pixels[3]==0xffff&&pixels[4]==0x1234);
    assert(geo_video_rgb565(pixels,4,NULL,2,2,0)==1&&pixels[0]==0xf800);
    assert(geo_video_rgb565(pixels,3,colors,2,2,12)==-1);
    assert(geo_video_rgb565(pixels,4,colors,2,2,7)==-1);
    assert(geo_video_rgb565(pixels,4,colors,321,1,1284)==-1);
    FILE *disk=fopen(argv[1],"r+b");assert(disk);
    fat_vol v;assert(!fat_mount(&v,rd,disk));
    assert(geo_core_check(NULL)==CORE_FILE_NO_CARD);
    assert(geo_core_check(&v)==CORE_FILE_OK);
    void *slot=mmap((void *)(uintptr_t)GEO_BLOB_VMA,GEO_BLOB_SLOT_SIZE,
                    PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(slot==(void *)(uintptr_t)GEO_BLOB_VMA);
    int error=-1;
    const struct geo_blob_exports *api=geo_core_load(&v,&error);
    assert(api&&error==CORE_FILE_OK);
    puts("Neo Geo firmware loader loaded exact flat overlay from FAT");
    /* Test allocation only, not a reservation recommendation for the device. */
    const uint32_t heap_size=64u*1024u*1024u;
    void *heap=mmap(NULL,heap_size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(heap!=MAP_FAILED);
    void *scratch=malloc(1024u*1024u);assert(scratch);
    const struct geo_blob_host host={sizeof host,NULL,log_out,clock_out,fatal,put,mkpath};
    const struct geo_blob_av av={video,audio,av_log};
    assert(api->open(&v,"/roms/neo/Test Cart.NEO",1,scratch,1024u*1024u,&av)==-1);
    assert(!api->init(heap,heap_size,&host));
    assert(api->init(heap,heap_size,&host)==-1);
    assert(api->open(&v,"/roms/neo/missing.neo",1,scratch,1024u*1024u,&av)==-2);
    int rc=api->open(&v,"/roms/neo/Test Cart.NEO",1,scratch,1024u*1024u,&av);
    fprintf(stderr,"Native flat open returned %d, %u sector read calls\n",rc,reads);
    assert(!rc);
    uint32_t fps=0,rate=0;
    assert(!api->timing(&fps,&rate)&&fps>=20000&&fps<=120000&&rate>=8000&&rate<=192000);
    printf("Geolith native timing: %u millihertz, %u Hz audio\n",fps,rate);
    assert(api->open(&v,"/roms/neo/Test Cart.NEO",1,scratch,1024u*1024u,&av)==-1);
    for(unsigned i=0;i<8;i++)assert(!api->frame(0,0));
    assert(videos>=8&&audio_frames>0);
    uint32_t state=api->state_size();
    assert(state>65536&&state<=1024u*1024u);
    assert(api->save(0,scratch,1024u*1024u)==-1); /* read-only volume */
    assert(api->load(0,scratch,1024u*1024u)==-3); /* absent slot */
    assert(!api->frame(0,0));
    api->close();api->close();
    assert(api->timing(&fps,&rate)==-1);
    assert(api->frame(0,0)==-1&&!api->state_size());
    assert(!write_requests);
    printf("Geolith native flat runtime passed: %u video callbacks, %u stereo frames, %u byte state, %u sector reads\n",
           videos,audio_frames,state,reads);
    /* Re-load the actual overlay through the firmware-facing session wrapper. */
    const uint32_t arena_size=heap_size+4u*1024u*1024u+GEO_VIDEO_MAX_W*GEO_VIDEO_MAX_H*2u;
    void *arena=mmap(NULL,arena_size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(arena!=MAP_FAILED);
    struct geo_session_memory mem={0};
    assert(geo_session_partition(arena,arena_size-1,&mem)==-1&&!mem.heap);
    assert(geo_session_partition((char *)arena+1,arena_size,&mem)==-1&&!mem.heap);
    assert(geo_session_partition(slot,arena_size,&mem)==-1&&!mem.heap);
    assert(geo_session_partition((void *)((uintptr_t)-1&~(uintptr_t)15u),arena_size,&mem)==-1);
    assert(!geo_session_partition(arena,arena_size,&mem));
    assert(mem.heap==arena&&mem.heap_size==heap_size&&mem.scratch_size==4u*1024u*1024u);
    /* Preflight the future launcher's still-live ranges before touching memory. */
    struct geo_session_range live[2]={{(uintptr_t)slot,GEO_BLOB_SLOT_SIZE},
                                     {(uintptr_t)arena+arena_size-1u,1u}};
    struct geo_session_memory checked={0};
    assert(geo_session_partition_checked(arena,arena_size,live,2,&checked)==-1&&!checked.heap);
    live[1].base=(uintptr_t)arena+arena_size;
    assert(!geo_session_partition_checked(arena,arena_size,live,2,&checked));
    assert(checked.heap==mem.heap&&checked.scratch==mem.scratch&&checked.video==mem.video);
    live[1].base=(uintptr_t)-1;live[1].bytes=2;
    assert(geo_session_partition_checked(arena,arena_size,live,2,&checked)==-1);
    assert(checked.heap==mem.heap&&checked.video==mem.video);
    assert(geo_session_partition_checked(arena,arena_size,NULL,1,&checked)==-1);
    assert(geo_session_partition_checked(arena,arena_size,live,65,&checked)==-1);
    assert((uintptr_t)mem.scratch==(uintptr_t)arena+heap_size);
    assert((uintptr_t)mem.video==(uintptr_t)mem.scratch+mem.scratch_size);
    expected_display=mem.video;
    const struct geo_session_output output={present,submit,av_log};
    struct geo_session_memory overlap=mem;overlap.scratch=mem.heap;
    assert(geo_session_begin(&v,"/roms/neo/Test Cart.NEO",1,&overlap,&host,&output)==-1);
    overlap=mem;overlap.heap=slot;
    assert(geo_session_begin(&v,"/roms/neo/Test Cart.NEO",1,&overlap,&host,&output)==-1);
    overlap=mem;overlap.heap_size=GEO_SESSION_HEAP_MIN-1u;
    assert(geo_session_begin(&v,"/roms/neo/Test Cart.NEO",1,&overlap,&host,&output)==-1);
    overlap=mem;overlap.scratch_size=GEO_SESSION_SCRATCH_MIN-1u;
    assert(geo_session_begin(&v,"/roms/neo/Test Cart.NEO",1,&overlap,&host,&output)==-1);
    /* Invalid addresses are never dereferenced: rejection precedes core load. */
    overlap=mem;overlap.heap=(void *)((uintptr_t)-1 & ~(uintptr_t)15u);
    assert(geo_session_begin(&v,"/roms/neo/Test Cart.NEO",1,&overlap,&host,&output)==-1);
    overlap=mem;overlap.video_pixels=0x80000000u;
    assert(geo_session_begin(&v,"/roms/neo/Test Cart.NEO",1,&overlap,&host,&output)==-1);
    overlap=mem;overlap.scratch=(void *)((uintptr_t)-1 & ~(uintptr_t)3u);
    assert(geo_session_begin(&v,"/roms/neo/Test Cart.NEO",1,&overlap,&host,&output)==-1);
    /* Legacy direct launch rejects other systems, nested paths and non-cart
     * files before reading even the first SD sector. */
    unsigned path_reads=reads;
    assert(geo_session_begin(&v,"/roms/pce/Test Cart.NEO",1,&mem,&host,&output)==-1);
    assert(geo_session_begin(&v,"/roms/neo/sub/Test Cart.NEO",1,&mem,&host,&output)==-1);
    assert(geo_session_begin(&v,"/roms/neo/../Test Cart.NEO",1,&mem,&host,&output)==-1);
    assert(geo_session_begin(&v,"/roms/neo/Test Cart.zip",1,&mem,&host,&output)==-1);
    char long_cart[256];
    memcpy(long_cart,"/roms/neo/",10);
    memset(long_cart+10,'a',237);
    memcpy(long_cart+247,".neo",5); /* 241-byte filename including extension */
    assert(geo_session_begin(&v,long_cart,1,&mem,&host,&output)==-1);
    assert(reads==path_reads);
    assert(geo_session_begin_arena(&v,"/roms/neo/Test Cart.NEO",1,arena,arena_size-1,&host,&output)==-1);
    assert(geo_session_begin_arena(&v,"/roms/neo/missing.neo",1,arena,arena_size,&host,&output)==-4);
    /* Use the actual scanner metadata, not the display name, for launch. */
    fat_dir dir;
    fat_dirent entry;
    assert(!fat_opendir(&v,"/roms/neo",&dir));
    assert(fat_readdir(&dir,&entry)&&!entry.is_dir);
    assert(!strcmp(entry.name,"Test Cart.NEO"));
    /* The checked launcher must reject a live range before scanning FAT. */
    struct geo_session_range launch_live={(uintptr_t)arena,16u};
    unsigned checked_reads=reads;
    assert(geo_session_begin_selected_checked(&v,"/roms/neo",entry.first_clus,
        entry.size,entry.ex_nofat,1,arena,arena_size,&launch_live,1,&host,&output)==-1);
    assert(reads==checked_reads);
    assert(geo_session_begin_selected_checked(&v,"/roms/neo",entry.first_clus,
        entry.size,entry.ex_nofat,1,arena,arena_size,NULL,1,&host,&output)==-1);
    assert(reads==checked_reads);
    /* Invalid launcher contracts must not even scan the SD directory. */
    unsigned preflight_reads=reads;
    struct geo_blob_host invalid_host=host;invalid_host.put=NULL;
    struct geo_session_output invalid_output=output;invalid_output.audio=NULL;
    assert(geo_session_begin_selected(&v,"/roms/neo",entry.first_clus,entry.size,
                                      entry.ex_nofat,1,arena,arena_size,&invalid_host,&output)==-1);
    assert(geo_session_begin_selected(&v,"/roms/neo",entry.first_clus,entry.size,
                                      entry.ex_nofat,1,arena,arena_size,&host,&invalid_output)==-1);
    assert(geo_session_begin_selected(NULL,"/roms/neo",entry.first_clus,entry.size,
                                      entry.ex_nofat,1,arena,arena_size,&host,&output)==-1);
    assert(geo_session_begin_selected(&v,NULL,entry.first_clus,entry.size,
                                      entry.ex_nofat,1,arena,arena_size,&host,&output)==-1);
    assert(reads==preflight_reads);
    assert(geo_session_begin_selected(&v,"/roms/neo",entry.first_clus,entry.size+1u,
                                      entry.ex_nofat,1,arena,arena_size,&host,&output)==-6);
    assert(geo_session_begin_selected(&v,"/roms/pce",entry.first_clus,entry.size,
                                      entry.ex_nofat,1,arena,arena_size,&host,&output)==-6);
    assert(!geo_session_begin_selected_checked(&v,"/roms/neo",entry.first_clus,entry.size,
                                       entry.ex_nofat,1,arena,arena_size,NULL,0,&host,&output));
    unsigned before=reads;
    assert(geo_session_begin_selected(&v,"/roms/neo",entry.first_clus,entry.size,
                                      entry.ex_nofat,1,arena,arena_size,&host,&output)==-1);
    assert(reads==before);
    assert(geo_session_begin_arena(&v,"/roms/neo/Test Cart.NEO",1,arena,arena_size,&host,&output)==-1);
    assert(geo_session_begin(&v,"/roms/neo/Test Cart.NEO",1,&mem,&host,&output)==-1);
    assert(geo_session_partition(arena,arena_size,&overlap)==-1);
    assert(!geo_session_timing(&fps,&rate)&&fps==59599&&rate==55943);
    for(unsigned k=0;k<8;k++)assert(!geo_session_frame(0,0));
    assert(present_count==8&&submitted>0&&submitted_rate==rate);
    unsigned paused_audio=submitted, paused_video=present_count;
    assert(!geo_session_present()&&present_count==paused_video+1);
    assert(submitted==paused_audio);
    assert(geo_session_save(-1)==-1&&geo_session_save(0)==-1);
    assert(geo_session_save(GEO_SAVE_SUSPEND)==-1);
    assert(geo_session_suspend()==-1 && geo_session_resume()==-3);
    assert(geo_session_load(0)==-3);
    assert(!write_requests&&!sector_writes);
    assert(!geo_session_reset());
    printf("GammaOS Neo Geo session passed: %u displayed frames, %u audio frames at %u Hz\n",
           present_count,submitted,submitted_rate);
    /* The overlay calls the real FAT writer via the host ABI. Only the
     * block-device and lock implementations are Linux test adapters. */
    fat_set_writer(&v,wr);
    assert(!geo_session_save(0));
    struct geo_sd_index index;
    assert(!geo_sd_index_get(&v,"/roms/neo/Test Cart.NEO",1,&index));
    assert(index.state_size==state);
    uint64_t indexed_key=index.key;
    assert(write_requests>=2&&sector_writes>0);
    unsigned char *saved=malloc(state);assert(saved);
    memcpy(saved,mem.scratch,state);
    assert(!geo_session_frame(0,0));
    assert(!geo_session_suspend());
    unsigned char *suspended=malloc(state);assert(suspended);
    memcpy(suspended,mem.scratch,state);
    geo_session_end();geo_session_end();
    assert(geo_session_frame(0,0)==-1&&geo_session_timing(&fps,&rate)==-1);
    assert(!fflush(disk)&&!fclose(disk));
    disk=fopen(argv[1],"rb");assert(disk);
    assert(!fat_mount(&v,rd,disk));
    assert(!geo_sd_index_get(&v,"/roms/neo/Test Cart.NEO",1,&index));
    assert(index.key==indexed_key&&index.state_size==state);
    assert(!geo_session_begin_selected(&v,"/roms/neo",entry.first_clus,entry.size,
                                       entry.ex_nofat,1,arena,arena_size,&host,&output));
    assert(geo_session_load(1)==-3);
    memset(mem.scratch,0,state);
    assert(!geo_session_load(0)&&!memcmp(saved,mem.scratch,state));
    assert(!geo_session_resume()&&!memcmp(suspended,mem.scratch,state));
    assert(!geo_session_load(0)&&!memcmp(saved,mem.scratch,state));
    assert(!geo_session_frame(0,0));
    assert(geo_session_save(0)==-1);
    geo_session_end();free(saved);free(suspended);
    printf("Neo Geo native overlay FAT state round-trip passed: %u bytes, %u sectors written\n",
           state,sector_writes);
    /* A fresh MVS launch must use the arcade BIOS and its native clock. */
    assert(!geo_session_begin_selected(&v,"/roms/neo",entry.first_clus,entry.size,
                                       entry.ex_nofat,0,arena,arena_size,&host,&output));
    assert(!geo_session_timing(&fps,&rate)&&rate==55555u);
    assert(geo_session_resume()==-3); /* AES suspend cannot enter an MVS session. */
    assert(!geo_session_frame(0,0));
    geo_session_end();
    assert(!munmap(arena,arena_size));
    assert(!fclose(disk));free(scratch);
    assert(!munmap(heap,heap_size));assert(!munmap(slot,GEO_BLOB_SLOT_SIZE));
    return 0;
}
