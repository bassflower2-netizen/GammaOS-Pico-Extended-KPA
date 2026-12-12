/* SPDX-License-Identifier: GPL-2.0-or-later; real owner/arbiter, stubbed platform. */
#define _GNU_SOURCE
#include "../../emu/saturn/saturn_kpa_owner.h"
#include "../../emu/gba/emu_ownership.h"
#include "../../emu/gba/core_file.h"
#include "image_fat_fixture.h"
#include "flat-identity.h"
#include <stdio.h>
#include <sys/mman.h>
static unsigned critical,critical_calls,reserves,syncs,cache_fail,frames,audios,save_fail;
static void *reservation;static unsigned reservation_bytes;
static size_t file_bytes;
void enter_critical_section(void) {assert(!critical);critical=1;++critical_calls;}
void exit_critical_section(void) {assert(critical==1);critical=0;}
static void excluded(void)
{
    for(int id=EMU_CORE_GBA;id<EMU_CORE_COUNT;id++)assert(!emu_core_acquire((enum emu_core_id)id));
    assert(!emu_core_acquire(0)&&!emu_core_acquire(EMU_CORE_COUNT));
    emu_core_release(EMU_CORE_PS1);assert(!emu_core_acquire(EMU_CORE_NEO));
}
static void transition(void *context)
{
    (void)context;excluded();assert(!saturn_kpa_api());
    assert(saturn_kpa_load((fat_vol *)(uintptr_t)1,0)==-2&&saturn_kpa_release()==-2);
    struct saturn_kpa_memory memory;assert(saturn_kpa_memory(&memory)==-2);
}
void *ayaneo_extended_arena_reserve(unsigned *bytes)
{++reserves;transition(0);*bytes=reservation_bytes;return reservation;}
int saturn_test_real_sync(void *,uint32_t);
int core_file_sync_code(void *base,uint32_t bytes)
{
    ++syncs;transition(0);assert(base==reservation&&bytes&&bytes<=SATURN_KPA_IMAGE);
    all((uint8_t *)reservation+SATURN_KPA_IMAGE,file_bytes,0);
    return cache_fail?-1:saturn_test_real_sync(base,bytes);
}
static void show(void *context,const uint16_t *p,unsigned w,unsigned h,size_t pitch)
{
    assert(context==&frames&&p&&w&&h&&pitch);++frames;excluded();
    assert(saturn_kpa_load((fat_vol *)(uintptr_t)1,0)==-2&&saturn_kpa_release()==-2);
}
static size_t sound(void *context,const int16_t *p,size_t n)
{assert(context==&frames&&p&&n);audios+=(unsigned)n;return n;}
static int save(void *context,const uint8_t *p,size_t n)
{assert(context==&frames&&p&&n==65536);excluded();assert(saturn_kpa_release()==-2);return save_fail?-1:0;}
static void available(void)
{
    assert(!critical&&!saturn_kpa_api());
    for(int id=EMU_CORE_GBA;id<EMU_CORE_COUNT;id++){assert(emu_core_acquire((enum emu_core_id)id));emu_core_release((enum emu_core_id)id);}
}
int main(int argc,char **argv)
{
    assert(!saturn_kpa_api()&&saturn_kpa_release()==-1);
    assert(saturn_test_real_sync(0,1)==-1&&saturn_test_real_sync((void *)(uintptr_t)1,0)==-1&&
        saturn_test_real_sync((void *)(UINTPTR_MAX-31u),32)==-1);
    assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f&&!fseek(f,0,SEEK_END));long count=ftell(f);assert(count>=64&&!fseek(f,0,SEEK_SET));
    file_bytes=(size_t)count;uint8_t *image=malloc(file_bytes);assert(image&&fread(image,1,file_bytes,f)==file_bytes&&!fclose(f));
    void *pool=mmap(0,SATURN_KPA_POOL+4096u,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(pool!=MAP_FAILED);
    reservation=pool;reservation_bytes=SATURN_KPA_POOL;
    struct saturn_kpa_memory memory,before;memset(&memory,0xa5,sizeof memory);memcpy(&before,&memory,sizeof before);
    assert(saturn_kpa_partition((void *)(uintptr_t)0x40000000u,SATURN_KPA_POOL,&memory)==-1&&!memcmp(&memory,&before,sizeof memory));
    assert(saturn_kpa_partition((void *)(uintptr_t)0xbe000000u,SATURN_KPA_POOL,&memory)==-1);
    assert(saturn_kpa_partition((void *)(UINTPTR_MAX-4095u),SATURN_KPA_POOL,&memory)==-1);
    assert(saturn_kpa_partition(pool,SATURN_KPA_POOL-4096,&memory)==-1&&saturn_kpa_partition(pool,SATURN_KPA_POOL,pool)==-1);
    assert(!saturn_kpa_partition(pool,SATURN_KPA_POOL,&memory));
    assert(memory.image==pool&&memory.image_bytes==SATURN_KPA_IMAGE&&memory.staging==(uint8_t *)pool+SATURN_KPA_IMAGE&&
        memory.staging_bytes==SATURN_KPA_STAGING&&memory.machine==(uint8_t *)pool+SATURN_KPA_IMAGE+SATURN_KPA_STAGING&&memory.machine_bytes==220u*1024u*1024u);
    const uint8_t program[]={0xd1,0x03,0xe0,0x5a,0x21,0x00,0xaf,0xfe,0x00,0x09,0x00,0x09,0x00,0x09,0x00,0x09,0x00,0x18,0x00,0x00};
    for(unsigned fat32=0;fat32<2;fat32++) {
        struct disk d;make_disk(&d,fat32,image,file_bytes);fat_vol volume;assert(!fat_mount(&volume,bread,&d));d.on_read=transition;
        available();
        for(int id=EMU_CORE_GBA;id<EMU_CORE_COUNT;id++) {
            assert(emu_core_acquire((enum emu_core_id)id));unsigned calls=reserves,reads=d.reads;
            assert(saturn_kpa_load(&volume,SATURN_TEST_IMAGE_CRC)==-2&&reserves==calls&&d.reads==reads);
            emu_core_release((enum emu_core_id)id);
        }
        const uintptr_t bad[]={0,0x40000000u,0xbe000000u,UINTPTR_MAX-4095u,(uintptr_t)pool+1};
        for(unsigned i=0;i<sizeof bad/sizeof *bad;i++) {
            reservation=(void *)bad[i];unsigned reads=d.reads;assert(saturn_kpa_load(&volume,SATURN_TEST_IMAGE_CRC)==-1&&d.reads==reads);available();
        }
        reservation=pool;reservation_bytes=128u*1024u*1024u;assert(saturn_kpa_load(&volume,SATURN_TEST_IMAGE_CRC)==-1);available();reservation_bytes=SATURN_KPA_POOL;
        unsigned reads=d.reads;assert(saturn_kpa_load(pool,SATURN_TEST_IMAGE_CRC)==-1&&d.reads==reads);available();
        volume.ctx=pool;assert(saturn_kpa_load(&volume,SATURN_TEST_IMAGE_CRC)==-1&&d.reads==reads);volume.ctx=&d;available();
        memset(pool,0xa5,SATURN_KPA_IMAGE);memset((uint8_t *)pool+SATURN_KPA_POOL,0xa5,4096);syncs=0;
        d.fail_lba=lba(&d,9);assert(saturn_kpa_load(&volume,SATURN_TEST_IMAGE_CRC)==-5&&!syncs);d.fail_lba=0;available();all(pool,SATURN_KPA_IMAGE,0xa5);all(memory.staging,file_bytes,0);
        assert(saturn_kpa_load(&volume,SATURN_TEST_IMAGE_CRC^1)==-1&&!syncs);available();all(pool,SATURN_KPA_IMAGE,0xa5);
        cache_fail=1;assert(saturn_kpa_load(&volume,SATURN_TEST_IMAGE_CRC)==-5&&syncs==1);cache_fail=0;available();
        assert(!saturn_kpa_load(&volume,SATURN_TEST_IMAGE_CRC));excluded();assert(!saturn_kpa_memory(&memory));
        assert(saturn_kpa_memory(pool)==-1);const struct saturn_lk_api *api=saturn_kpa_api();assert(api&&!api->seed(0x10203040u));
        struct saturn_lk_config cfg={.size=sizeof cfg,.version=1,.pointer_bits=sizeof(void *)*8u,.flags=SATURN_LK_BOOTSTRAP|(fat32?SATURN_LK_PAL:0),
            .context=&frames,.video=show,.audio=sound,.save_backup=save};
        reads=d.reads;volume.mounted=0;
        assert(!api->begin(memory.machine,memory.machine_bytes,&cfg)&&!api->bootstrap(0,program,sizeof program,0x06001000,0x06001000)&&!api->frame());
        assert(frames&&audios&&api->backup_dirty()==1&&saturn_kpa_release()==-2&&d.reads==reads);excluded();
        save_fail=1;assert(api->end()==-5&&saturn_kpa_release()==-2);excluded();
        save_fail=0;assert(!api->end()&&!saturn_kpa_release());volume.mounted=1;available();
        memset(&memory,0xa5,sizeof memory);memcpy(&before,&memory,sizeof before);assert(saturn_kpa_memory(&memory)==-1&&!memcmp(&memory,&before,sizeof memory));
        assert(!saturn_kpa_partition(pool,SATURN_KPA_POOL,&memory));all((uint8_t *)pool+SATURN_KPA_POOL,4096,0xa5);free(d.bytes);
    }
    assert(critical_calls&&syncs&&reserves&&!critical&&!munmap(pool,SATURN_KPA_POOL+4096u));free(image);
    puts("Saturn real KPA owner/arbiter: 256 MiB partition/live exclusions, all-core contention, no-I/O preflight, actual cache helper, fragmented FAT16/FAT32 loading, owned 220 MiB SH-2/AV/backup and dirty retention/release passed");return 0;
}
