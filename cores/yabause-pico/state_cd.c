/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "state_cd.h"
#include "cs2.h"
#include <string.h>
extern void SaturnCs2CaptureSubcode(uint32_t out[2]);
extern void SaturnCs2RestoreSubcode(const uint32_t in[2]);

/* The pinned CD block updates the filter pointer without always updating
 * its register (e.g. READ FILE). Save the actual route independently. */
static int filter_id(filter_struct *f,uint8_t *out)
{
    if(!f){*out=255;return 0;}
    for(unsigned i=0;i<MAX_SELECTORS;i++)
        if(f==Cs2Area->filter+i){*out=(uint8_t)i;return 0;}
    return -1;
}

int saturn_cd_capture(void **target)
{
    Cs2 *c=Cs2Area;
    uint8_t routes[5];
    if(filter_id(c->outconcddev,routes) || filter_id(c->outconmpegfb,routes+1) ||
       filter_id(c->outconmpegbuf,routes+2) || filter_id(c->outconmpegrom,routes+3) ||
       filter_id(c->outconhost,routes+4))return -1;
    uint32_t fields[]={c->_statuscycles,c->maxrepeat,c->curdirsize,c->curdirfidoffset,
                       c->numfiles,(uint32_t)c->workblock.size,c->workblock.FAD};
    uint8_t meta[]={c->workblock.cn,c->workblock.fn,c->workblock.sm,c->workblock.ci,
                    c->mpegmode.vidplaymode,c->mpegmode.dectimingmode,
                    c->mpegmode.outmode,c->mpegmode.slmode};
    int start=MemStateWriteHeader(target,"OCD2",2);
    MemStateWrite(fields,1,sizeof fields,target);
    MemStateWrite(routes,1,sizeof routes,target);
    MemStateWrite(meta,1,sizeof meta,target);
    MemStateWrite(c->transscodeq,1,sizeof c->transscodeq,target);
    MemStateWrite(c->transscoderw,1,sizeof c->transscoderw,target);
    MemStateWrite(c->workblock.data,1,sizeof c->workblock.data,target);
    uint32_t subcode[2];SaturnCs2CaptureSubcode(subcode);
    MemStateWrite(subcode,4,2,target);
    uint32_t playtype=(uint32_t)c->playtype;
    MemStateWrite(&playtype,4,1,target);
    return MemStateFinishHeader(target,start)==12+(int)SATURN_CD_AUX_BYTES?0:-1;
}

static uint32_t word(const uint8_t *p)
{uint32_t v;memcpy(&v,p,4);return v;}
static uint16_t half(const uint8_t *p)
{uint16_t v;memcpy(&v,p,2);return v;}

static int sector_size(uint32_t size)
{return size==2048u || size==2324u || size==2336u || size==2340u || size==2352u;}

/* CS2 v2 places six indices, five words of cursor/accounting data, the
 * blocks and the partition table immediately before the filter array.
 * Parse unaligned bytes and reject unsafe indices BEFORE Cs2LoadState
 * forms any pointers. Exact pinned component length is checked by caller. */
int saturn_cd_check(const uint8_t *data,const struct saturn_state_envelope *env)
{
    const struct saturn_core_chunk *chunk=&env->core[1];
    const uint8_t *p=data+chunk->offset;
    const size_t tail=sizeof(filter_struct)*MAX_SELECTORS+sizeof(dirrec_struct)*MAX_FILES+
        11u+2u*sizeof(mpegcon_struct)+2u*sizeof(mpegstm_struct);
    const size_t stride=5u+MAX_BLOCKS;
    const size_t prefix=4u+sizeof(blockregs_struct)+4u+6u+4u;
    const size_t selector_pos=prefix+8u+102u*4u+7u*4u+5u+12u+2u+8u;
    if(chunk->bytes!=selector_pos+26u+sizeof(block_struct)*MAX_BLOCKS+
                     stride*MAX_SELECTORS+tail || word(p)!=(uint32_t)Cs2Area->carttype)return -1;
    const uint8_t *sel=p+selector_pos,*blocks=sel+26,*part=blocks+sizeof(block_struct)*MAX_BLOCKS;
    const uint8_t *filters=part+stride*MAX_SELECTORS;
    for(unsigned i=0;i<6;i++)if(sel[i]!=255u && sel[i]>=MAX_SELECTORS)return -1;
    if(word(sel+18)>MAX_BLOCKS)return -1;
    uint8_t seen[MAX_BLOCKS]={0};
    unsigned allocated=0;
    for(unsigned i=0;i<MAX_SELECTORS;i++) {
        const uint8_t *row=part+i*stride;
        const uint8_t *f=filters+i*sizeof(filter_struct);
        unsigned yes=f[offsetof(filter_struct,condtrue)],no=f[offsetof(filter_struct,condfalse)];
        if((yes!=255 && yes>=MAX_SELECTORS) || (no!=255 && no>=MAX_SELECTORS) ||
           row[4+MAX_BLOCKS]>MAX_BLOCKS)return -1;
        unsigned used=row[4+MAX_BLOCKS];
        uint32_t total=0;
        for(unsigned j=0;j<MAX_BLOCKS;j++) {
            unsigned index=row[4+j];
            if(j>=used) { if(index!=255u)return -1;continue; }
            if(index>=MAX_BLOCKS || seen[index])return -1;
            seen[index]=1;allocated++;
            uint32_t len=word(blocks+index*sizeof(block_struct));
            if(!sector_size(len))return -1;
            total+=len;
        }
        uint32_t size=word(row);
        if(size!=total && (used || size!=UINT32_MAX))return -1;
    }
    if(word(sel+18)!=MAX_BLOCKS-allocated)return -1;
    for(unsigned i=0;i<MAX_BLOCKS;i++)
        if(!seen[i] && word(blocks+i*sizeof(block_struct))!=UINT32_MAX)return -1;
    const uint8_t *modes=p+prefix+8u+102u*4u+8u;
    if(!sector_size(word(modes)) || !sector_size(word(modes+4)))return -1;
    uint32_t info=word(modes+12),type=word(modes+16);
    if(info!=UINT32_MAX) {
        static const uint32_t spans[]={408u,12u,254u*12u,10u,24u};
        uint32_t cursor=word(p+prefix);
        if(info>=sizeof spans/sizeof *spans || (cursor&1u) || cursor>=spans[info])return -1;
    }
    if(type==UINT32_MAX)return 0;
    /* GET, GET+DELETE and PUT. The prepared core keeps the active
     * partition's number in sync with its live pointer. */
    unsigned route=env->system[SYS_CD_PARTITION];
    if((type!=0u && type!=2u && type!=3u) || route>=MAX_SELECTORS ||
       route!=sel[5])return -1;
    const uint8_t *row=part+route*stride;
    uint32_t offset=word(sel+6),current=word(sel+10);
    unsigned first=half(sel+14),count=half(sel+16),available=row[4+MAX_BLOCKS];
    /* The final word leaves a legal terminal cursor (current==count,
     * offset==0) until the guest ends the transfer or performs the extra
     * GET+DELETE read. PUT appends its new sectors, so first need not be 0. */
    if(!count || current>count || first>available ||
       count>available-first || (offset&3u) || (current==count && offset))return -1;
    const uint32_t putsize=word(modes+4);
    for(unsigned j=0;j<count;j++) {
        /* All prepared CPU and DMA paths index first+current.
         * GET+DELETE frees exactly this request; PUT blocks use putsize. */
        unsigned index=row[4+first+j];
        uint32_t len=word(blocks+index*sizeof(block_struct));
        if(!sector_size(len) || (type==3u && len!=putsize) ||
           (j==current && offset>=len))return -1;
    }
    return 0;
}

static filter_struct *route(Cs2 *c,uint8_t id)
{return id==255u?NULL:&c->filter[id];}

void saturn_cd_apply(const uint8_t *data,const struct saturn_state_envelope *env)
{
    Cs2 *c=Cs2Area;
    const uint8_t *p=data+env->cd_offset;
    c->_statuscycles=word(p);c->maxrepeat=word(p+4);
    c->curdirsize=word(p+8);c->curdirfidoffset=word(p+12);c->numfiles=word(p+16);
    c->workblock.size=(s32)word(p+20);c->workblock.FAD=word(p+24);p+=28;
    c->outconcddev=route(c,p[0]);c->outconmpegfb=route(c,p[1]);
    c->outconmpegbuf=route(c,p[2]);c->outconmpegrom=route(c,p[3]);
    c->outconhost=route(c,p[4]);p+=5;
    c->workblock.cn=p[0];c->workblock.fn=p[1];c->workblock.sm=p[2];c->workblock.ci=p[3];
    c->mpegmode.vidplaymode=p[4];c->mpegmode.dectimingmode=p[5];
    c->mpegmode.outmode=p[6];c->mpegmode.slmode=p[7];p+=8;
    memcpy(c->transscodeq,p,sizeof c->transscodeq);p+=sizeof c->transscodeq;
    memcpy(c->transscoderw,p,sizeof c->transscoderw);p+=sizeof c->transscoderw;
    memcpy(c->workblock.data,p,sizeof c->workblock.data);p+=sizeof c->workblock.data;
    const uint32_t subcode[]={word(p),word(p+4)};SaturnCs2RestoreSubcode(subcode);
    c->playtype=(int)word(p+8);
    c->_periodiccycles=env->system[SYS_CD_CYCLES];
    unsigned partition=env->system[SYS_CD_PARTITION];
    c->datatranspartition=partition==255u?NULL:&c->partition[partition];
}
