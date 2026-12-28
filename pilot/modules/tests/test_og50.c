/* Exercise the actual mapped-data transaction against a private 6.01 image. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../videomodel/fx30_vm_tables.h"
#include "../videomodel/og50_data.h"
#include "../videomodel/av_transaction.h"
#define N(a) (sizeof(a)/sizeof(*(a)))
static int run(uint8_t *buf,size_t size,int apply,int *already) {
    return av_transaction(buf,0,size,OG50_AV,N(OG50_AV),OG50_GUARDS,N(OG50_GUARDS),apply,already);
}
int main(int argc,char **argv) {
    assert(argc==2);
    FILE *f=fopen(argv[1],"rb"); assert(f);
    size_t size=0x3d0000;
    uint8_t *buf=malloc(size),*orig=malloc(size),*snapshot=malloc(size);
    assert(buf && orig && snapshot && fread(orig,1,size,f)==size); fclose(f);
    memcpy(buf,orig,size);
    int already=0;
    assert(N(OG50_AV)==475 && N(OG50_GUARDS)==31);
    assert(run(buf,size-0x10000,1,&already)<0 && !memcmp(buf,orig,size));
    for(size_t i=0;i<N(OG_AVCAM);i++) {
        const struct vm_patch *p=&OG_AVCAM[i];
        memcpy(buf+p->addr,p->patch,p->len);
    }
    memcpy(snapshot,buf,size);
    assert(run(buf,size,1,&already)==-42 && !memcmp(buf,snapshot,size));
    assert(run(buf,size,0,&already)==-42 && !memcmp(buf,snapshot,size));
    memcpy(buf,orig,size);
    buf[OG50_GUARDS[0].addr]^=1;
    assert(run(buf,size,1,&already)==-44);
    buf[OG50_GUARDS[0].addr]^=1; assert(!memcmp(buf,orig,size));
    assert(run(buf,size,1,&already)==1 && !already);
    assert(run(buf,size,1,&already)==0 && already);
    for(size_t i=0;i<N(OG_AVCAM);i++) {
        const struct vm_patch *p=&OG_AVCAM[i];
        assert(!memcmp(buf+p->addr,p->patch,p->len));
    }
    buf[OG50_AV[0].addr]^=0x80;
    assert(run(buf,size,0,&already)==-42);
    buf[OG50_AV[0].addr]^=0x80;
    assert(run(buf,size,0,&already)==1 && !already && !memcmp(buf,orig,size));
    assert(run(buf,size,0,&already)==0 && already);
    free(buf); free(orig); free(snapshot);
    puts("OK: FX30 6.01 PAL av-cam, 475 sites / 31 guards, mixed rejection and exact restore");
}
