/* SPDX-License-Identifier: GPL-2.0-or-later; original fixtures only. */
#define _GNU_SOURCE
#include "image.h"
#include "lk_api.h"
#include "flat-identity.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
static const struct saturn_lk_api *(*query)(uint32_t,uint32_t);
const struct saturn_lk_api *saturn_test_query(uint32_t version,uint32_t bytes)
{return query(version,bytes);}
int saturn_api_fixture(void);
static uint32_t word(const unsigned char *p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static void put(unsigned char *p,uint32_t value)
{for(unsigned i=0;i<4;i++)p[i]=(unsigned char)(value>>(i*8));}
static uint32_t crc(unsigned char *p,size_t bytes)
{
    uint32_t c=UINT32_MAX;put(p+48,0);
    for(size_t i=0;i<bytes;i++){c^=p[i];for(unsigned j=0;j<8;j++)c=(c>>1)^(UINT32_C(0xedb88320)&(0u-(c&1u)));}
    c=~c;put(p+48,c);return c;
}
static void reject(void *dest,size_t cap,const void *source,size_t bytes,uint32_t expected)
{
    unsigned char *snapshot=malloc(cap);assert(snapshot);memcpy(snapshot,dest,cap);
    struct saturn_image out,previous;memset(&out,0xa5,sizeof out);memcpy(&previous,&out,sizeof out);
    assert(saturn_image_load(dest,cap,source,bytes,expected,&out)==-1);
    assert(!memcmp(&out,&previous,sizeof out)&&!memcmp(dest,snapshot,cap));free(snapshot);
}
int main(int argc,char **argv)
{
    assert(argc==2);FILE *file=fopen(argv[1],"rb");assert(file&&!fseek(file,0,SEEK_END));
    long length=ftell(file);assert(length>=64&&length<32*1024*1024&&!fseek(file,0,SEEK_SET));
    size_t bytes=(size_t)length;unsigned char *image=malloc(bytes+1),*mutant=malloc(bytes+1);assert(image&&mutant);
    assert(fread(image,1,bytes,file)==bytes&&!fclose(file));image[bytes]=0;
    uint32_t size=word(image+24),data=word(image+28);assert(size<=SATURN_IMAGE_MAX&&size>data);
    size_t capacity=size+SATURN_IMAGE_ALIGN;
    unsigned char *dest[2];
    for(unsigned i=0;i<2;i++) {
        dest[i]=mmap(0,capacity,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        assert(dest[i]!=MAP_FAILED);memset(dest[i],0xa5,capacity);
    }
    reject(dest[0],capacity,image,0,SATURN_TEST_IMAGE_CRC);
    reject(dest[0],capacity,image,63,SATURN_TEST_IMAGE_CRC);
    reject(dest[0],capacity,image,bytes-1,SATURN_TEST_IMAGE_CRC);
    reject(dest[0],capacity,image,bytes+1,SATURN_TEST_IMAGE_CRC);
    reject(dest[0],capacity,image,bytes,SATURN_TEST_IMAGE_CRC^1u);
    reject(dest[0],size-1,image,bytes,SATURN_TEST_IMAGE_CRC);
    reject(dest[0]+1,capacity-1,image,bytes,SATURN_TEST_IMAGE_CRC);
    reject(dest[0],capacity,(const void *)(UINTPTR_MAX-31u),64,SATURN_TEST_IMAGE_CRC);
    struct saturn_image out;
    assert(saturn_image_load((void *)(UINTPTR_MAX-(SATURN_IMAGE_ALIGN-1u)),SATURN_IMAGE_ALIGN,image,bytes,SATURN_TEST_IMAGE_CRC,&out)==-1);
    assert(saturn_image_load(dest[0],capacity,image,bytes,SATURN_TEST_IMAGE_CRC,(void *)dest[0])==-1);
    assert(saturn_image_load(dest[0],capacity,image,bytes,SATURN_TEST_IMAGE_CRC,(void *)image)==-1);
    memcpy(dest[0],image,bytes);reject(dest[0],capacity,dest[0],bytes,SATURN_TEST_IMAGE_CRC);memset(dest[0],0xa5,capacity);
    const struct {unsigned offset;uint32_t value;} invalid[]={
        {0,0},{8,2},{12,63},{16,0},{20,0},{24,0},{24,SATURN_IMAGE_MAX+32u},
        {24,31},{28,0},{28,SATURN_IMAGE_MAX},{32,0},{32,data},{36,0},{36,65537},
        {40,65},{44,64},{52,2},{56,1},{60,1}
    };
    for(unsigned i=0;i<sizeof invalid/sizeof *invalid;i++) {
        memcpy(mutant,image,bytes);put(mutant+invalid[i].offset,invalid[i].value);
        uint32_t identity=crc(mutant,bytes);reject(dest[0],capacity,mutant,bytes,identity);
    }
    /* CRC is independently tested on unmodified header/metadata and bad data. */
    memcpy(mutant,image,bytes);mutant[bytes-1]^=1;reject(dest[0],capacity,mutant,bytes,SATURN_TEST_IMAGE_CRC);
    assert(word(image+36)>=2);
    for(unsigned i=0;i<5;i++) {
        memcpy(mutant,image,bytes);
        if(i==0)put(mutant+64,1); /* unaligned target */
        if(i==1)put(mutant+64,data); /* outside initialized data */
        if(i==2)put(mutant+68,size); /* out-of-image addend */
        if(i==3)put(mutant+72,word(mutant+64)); /* duplicate/overlap */
        if(i==4)put(mutant+72,0); /* unsorted */
        uint32_t identity=crc(mutant,bytes);reject(dest[0],capacity,mutant,bytes,identity);
    }
    /* Distinct addresses and a same-address reload must all restore zero BSS,
     * reset the private seed guard and run real API fixtures, without dlopen. */
    for(unsigned run=0;run<3;run++) {
        unsigned slot=run&1u;memset(dest[slot],0xa5,capacity);
        assert(!saturn_image_load(dest[slot],capacity,image,bytes,SATURN_TEST_IMAGE_CRC,&out));
        assert(out.base==dest[slot]&&out.bytes==size&&out.identity==SATURN_TEST_IMAGE_CRC);
        for(size_t i=data;i<size;i++)assert(dest[slot][i]==0);
        __builtin___clear_cache((char *)dest[slot],(char *)dest[slot]+size);
        query=(const struct saturn_lk_api *(*)(uint32_t,uint32_t))out.query;
        assert(!saturn_api_fixture());
        for(size_t i=size;i<capacity;i++)assert(dest[slot][i]==0xa5);
    }
    for(unsigned i=0;i<2;i++)assert(!munmap(dest[i],capacity));
    free(image);free(mutant);
    puts("Saturn flat loader: identity/target/ABI/bounds/fixup rejection before writes, zero BSS, guarded spans, distinct-address and same-address real SH-2/AV/input/backup API execution passed");return 0;
}
