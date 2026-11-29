#include "geo_cart_path.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>
static unsigned rd(void *ctx,uint32_t lba,uint32_t n,void *p)
{
    FILE *f=ctx;
    return fseek(f,(long)lba*512,SEEK_SET)?0:(unsigned)fread(p,512,n,f);
}
int main(int argc,char **argv)
{
    assert(argc==2);
    FILE *disk=fopen(argv[1],"rb");assert(disk);
    fat_vol v;assert(!fat_mount(&v,rd,disk));
    fat_file f;assert(!fat_open(&v,"/roms/neo/Test Cart.NEO",&f));
    fat_dir d; fat_dirent e;
    assert(!fat_opendir(&v,"/roms/neo",&d));
    unsigned seen=0;
    for (;;) {
        memset(&e,0xa5,sizeof e);
        if (!fat_readdir(&d,&e)) break;
        assert(e.ex_nofat==0 && e.ex_dir_len==0);
        if (fat_name_eq(e.name,"Test Cart.NEO")) {
            assert(e.first_clus==f.first_clus && e.size==f.size);
            ++seen;
        }
    }
    assert(seen==1);
    char name[256]="unchanged";
    assert(!geo_cart_path(&v,"/roms/neo",f.first_clus,f.size,f.ex_nofat,name,sizeof name));
    assert(!strcmp(name,"/roms/neo/Test Cart.NEO"));
    /* Exact capacity includes the terminating NUL; failure must not write. */
    const size_t need=sizeof "/roms/neo/Test Cart.NEO";
    memset(name,0xa5,sizeof name);
    assert(!geo_cart_path(&v,"/roms/neo",f.first_clus,f.size,f.ex_nofat,name,need));
    assert(!strcmp(name,"/roms/neo/Test Cart.NEO"));
    assert((unsigned char)name[need]==0xa5);
    memset(name,0xa5,sizeof name);
    assert(geo_cart_path(&v,"/roms/neo",f.first_clus,f.size,f.ex_nofat,name,need-1)!=0);
    for(size_t i=0;i<sizeof name;i++) assert((unsigned char)name[i]==0xa5);
    assert(geo_cart_path(&v,"/roms/neo",f.first_clus,f.size,2,name,sizeof name)!=0);
    for(size_t i=0;i<sizeof name;i++) assert((unsigned char)name[i]==0xa5);
    strcpy(name,"unchanged");
    assert(geo_cart_path(&v,"/roms/neo",f.first_clus,f.size,f.ex_nofat,name,20)!=0);
    assert(!strcmp(name,"unchanged"));
    assert(geo_cart_path(&v,"/roms/neo",f.first_clus,f.size+1,f.ex_nofat,name,sizeof name)!=0);
    assert(geo_cart_path(&v,"/roms/neo",f.first_clus+1000,f.size,f.ex_nofat,name,sizeof name)!=0);
    assert(geo_cart_path(&v,"/roms/neo",f.first_clus,f.size,!f.ex_nofat,name,sizeof name)!=0);
    assert(geo_cart_path(&v,"/roms/pce",f.first_clus,f.size,f.ex_nofat,name,sizeof name)!=0);
    assert(geo_cart_path(&v,"/roms/neo",f.first_clus,0,f.ex_nofat,name,sizeof name)!=0);
    assert(geo_cart_path(&v,"/roms/neo",f.first_clus,f.size,f.ex_nofat,NULL,sizeof name)!=0);
    assert(!strcmp(name,"unchanged"));
    assert(!fclose(disk));
    puts("Neo Geo original SD cartridge path recovery passed");
    return 0;
}
