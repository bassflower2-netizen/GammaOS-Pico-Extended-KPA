/* Real FAT image test. All fixture files are synthetic. */
#include "pce_sd_io.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static FILE *img;
static int fail_reads;
static unsigned read_blocks(void *ctx,uint32_t lba,uint32_t count,void *p)
{
    (void)ctx;
    if(fail_reads||fseek(img,(long)lba*512,SEEK_SET))return 0;
    return (unsigned)fread(p,512,count,img);
}
int main(int argc,char **argv)
{
    assert(argc==2||(argc==3&&!strcmp(argv[2],"fragmented")));
    img=fopen(argv[1],"rb");assert(img);
    fat_vol v;assert(fat_mount(&v,read_blocks,0)==0);
    uint32_t n=0;
    assert(pce_sd_io.open("/pico/disc/track.bin",&n)<0);
    assert(pce_sd_io_begin(&v,"/roms/../bios")<0);
    assert(pce_sd_io_begin(&v,"/roms/pcecd")==0);
    assert(pce_sd_io_begin(&v,"/roms/pcecd")<0);
    assert(pce_sd_io.open("/pico/disc/../syscard3.pce",&n)<0);
    assert(pce_sd_io.open("/pico/disc/nested/track.bin",&n)<0);
    assert(pce_sd_io.open("/pico/disc/missing.bin",&n)<0);
    assert(pce_sd_io.open("/pico/disc/track.txt",&n)<0);
    int bios=pce_sd_io.open("/pico/bios/syscard3.pce",&n);
    assert(bios>=0&&n==262144);
    unsigned char data[4096];
    assert(pce_sd_io.read_at(bios,0,data,32)==32);
    for(unsigned i=0;i<32;i++)assert(data[i]==0xa5);
    int cue=pce_sd_io.open("/pico/disc/Test Disc.cue",&n);
    assert(cue>=0&&n>0&&n<sizeof data);
    assert(pce_sd_io.read_at(cue,0,data,n)==(int)n);
    assert(!memcmp(data,"FILE ",5));
    int track=pce_sd_io.open("/pico/disc/track.bin",&n);
    assert(track>=0&&n==524288);
    const uint32_t offsets[]={0,511,4093,409600,17,520192};
    for(unsigned j=0;j<sizeof offsets/sizeof offsets[0];j++){
        uint32_t at=offsets[j];
        assert(pce_sd_io.read_at(track,at,data,sizeof data)==sizeof data);
        for(unsigned i=0;i<sizeof data;i++)
            assert(data[i]==(unsigned char)(((at+i)>>11)^((at+i)&255)));
    }
    assert(pce_sd_io.read_at(track,n-1,data,2)<0);
    assert(pce_sd_io.read_at(track,0xffffffffu,data,8)<0);
    fail_reads=1;
    assert(pce_sd_io.read_at(track,0,data,512)<0);
    fail_reads=0;
    pce_sd_io.close(track);
    assert(pce_sd_io.read_at(track,0,data,1)<0);
    pce_sd_io.close(cue);pce_sd_io.close(bios);
    int ids[104];
    for(unsigned i=0;i<104;i++){
        ids[i]=pce_sd_io.open("/pico/disc/track.bin",&n);assert(ids[i]>=0);
    }
    assert(pce_sd_io.open("/pico/disc/track.bin",&n)<0);
    pce_sd_io_end();
    assert(pce_sd_io.read_at(ids[0],0,data,1)<0);
    assert(pce_sd_io_begin(&v,"/roms/pcecd")==0);
    assert(pce_sd_io.open("/pico/disc/track.bin",&n)>=0);
    if(argc==3){
        /* A 10 MiB file cannot fit in any free extent of the prepared FAT32
         * image. Prove the fixture really has a broken cluster chain. */
        assert(!strcmp(argv[2],"fragmented")&&v.is_fat32);
        int large=pce_sd_io.open("/pico/disc/Large Disc.bin",&n);
        assert(large>=0&&n==10u*1024u*1024u);
        fat_file f;
        assert(fat_open(&v,"/roms/pcecd/Large Disc.bin",&f)==0);
        uint32_t cluster=f.first_clus;
        int fragmented=0;
        for(uint32_t i=1;i<(n+511u)/(512u*v.sec_per_clus);i++){
            unsigned char sector[512];
            uint32_t off=cluster*4u;
            assert(read_blocks(0,v.fat_start+off/512u,1,sector)==1);
            uint32_t next=(uint32_t)sector[off%512u] |
                ((uint32_t)sector[off%512u+1u]<<8) |
                ((uint32_t)sector[off%512u+2u]<<16) |
                ((uint32_t)sector[off%512u+3u]<<24);
            next&=0x0fffffffu;
            assert(next>=2&&next<0x0ffffff8u);
            if(next!=cluster+1u)fragmented=1;
            cluster=next;
        }
        assert(fragmented);
        const uint32_t points[]={0,4093,4u*1024u*1024u-2048u,
            4u*1024u*1024u+333u,8u*1024u*1024u-511u,
            8u*1024u*1024u+17u,10u*1024u*1024u-4096u};
        for(unsigned j=0;j<sizeof points/sizeof points[0];j++){
            uint32_t at=points[j];
            assert(pce_sd_io.read_at(large,at,data,sizeof data)==sizeof data);
            for(unsigned i=0;i<sizeof data;i++)
                assert(data[i]==(unsigned char)(((at+i)>>11)^((at+i)&255)));
        }
        pce_sd_io.close(large);
    }
    pce_sd_io_end();fclose(img);
    puts("PCE SD CD bridge: real FAT fixture, random reads, optional fragmented 10 MiB disc, path bounds, I/O failures, 104 handles and session cleanup passed");
    return 0;
}
