/* SPDX-License-Identifier: GPL-2.0-or-later; standard SHA-256 known-answer tests. */
#include "blob_hash.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void check(Ps1BlobHash *h,const char *want)
{
    const uint8_t *p=ps1_blob_hash_final(h);char out[65];
    for(unsigned i=0;i<32;i++)snprintf(out+i*2,3,"%02x",p[i]);
    assert(!strcmp(out,want));
}
int main(void)
{
    Ps1BlobHash h;ps1_blob_hash_init(&h);
    check(&h,"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    ps1_blob_hash_init(&h);ps1_blob_hash_update(&h,(const uint8_t *)"a",1);
    ps1_blob_hash_update(&h,(const uint8_t *)"bc",2);
    check(&h,"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    uint8_t data[65];memset(data,'a',sizeof(data));ps1_blob_hash_init(&h);
    for(unsigned n=0;n<1000000;) {unsigned k=1000000-n;if(k>sizeof(data))k=sizeof(data);ps1_blob_hash_update(&h,data,k);n+=k;}
    check(&h,"cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    puts("PS1 overlay repository SHA-256 empty/abc/million-byte split-update vectors passed");return 0;
}
