/* SPDX-License-Identifier: GPL-2.0-or-later; framing is not restore authority. */
#include "../../emu/ps1/ps1_state_file.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void filled(const uint8_t *p,unsigned n,uint8_t v)
{for(unsigned i=0;i<n;i++)assert(p[i]==v);}
int main(int argc,char **argv)
{
    assert(argc==2);uint8_t record[4096],out[8192],gold[8192];
    struct ps1_blob_identity id={.size=sizeof(id),.format=PS1_BLOB_IDENTITY_FORMAT,
        .cd=1,.region=1,.fractional=1,.card_enabled=3};
    for(unsigned i=0;i<32;i++){id.build[i]=(uint8_t)i;id.media[i]=(uint8_t)(128+i);}
    for(unsigned i=0;i<sizeof(record);i++)record[i]=(uint8_t)i;
    memset(out,0xa5,sizeof(out));uint32_t used=0x12345678u;
    assert(ps1_state_file_pack(out,4096,&id,record,sizeof(record),&used)==PS1_BLOB_ARGUMENT);
    assert(used==0x12345678u);filled(out,sizeof(out),0xa5);
    assert(ps1_state_file_pack(out,sizeof(out),&id,out,4096,&used)==PS1_BLOB_ARGUMENT);
    assert(ps1_state_file_pack(out,sizeof(out),&id,record,sizeof(record),(void *)out)==PS1_BLOB_ARGUMENT);
    assert(ps1_state_file_pack((void *)(uintptr_t)-32,sizeof(out),&id,record,sizeof(record),&used)==PS1_BLOB_ARGUMENT);
    assert(used==0x12345678u);filled(out,sizeof(out),0xa5);
    assert(!ps1_state_file_pack(out,sizeof(out),&id,record,sizeof(record),&used));
    assert(used==sizeof(record)+PS1_STATE_FILE_HEADER&&!memcmp(out+PS1_STATE_FILE_HEADER,record,sizeof(record)));
    filled(out+used,sizeof(out)-used,0xa5);assert(!ps1_state_file_check(out,used,&id,sizeof(record)));
    memcpy(gold,out,sizeof(out));
    for(unsigned i=0;i<PS1_STATE_FILE_HEADER;i++) {
        out[i]^=1;assert(ps1_state_file_check(out,used,&id,sizeof(record))!=0);out[i]^=1;
    }
    out[used-1]^=1;assert(ps1_state_file_check(out,used,&id,sizeof(record))==PS1_BLOB_CHANGED);out[used-1]^=1;
    struct ps1_blob_identity other=id;other.media[0]^=1;
    assert(ps1_state_file_check(out,used,&other,sizeof(record))==PS1_BLOB_CHANGED);
    other=id;other.card_enabled=0;assert(ps1_state_file_check(out,used,&other,sizeof(record))==PS1_BLOB_CHANGED);
    assert(ps1_state_file_check(out,used+1,&id,sizeof(record))==PS1_BLOB_ARGUMENT);
    assert(ps1_state_file_check(out,used,&id,sizeof(record)-1)==PS1_BLOB_ARGUMENT);
    assert(!memcmp(out,gold,sizeof(out)));
    FILE *f=fopen(argv[1],"wb");assert(f&&fwrite(out,1,used,f)==used&&!fclose(f));
    puts("PS1 framed export exact bytes, all header-byte mutations, payload/profile/size/alias rejection and no-output failure passed");
    return 0;
}
