/* Host-only compiled image inventory. */
#include <stdio.h>
#include "fx30_vm_tables.h"
#include "og4_order.h"
typedef uint32_t u32;
typedef uint8_t u8;
#include "../playback/pb_data.h"
#include "../playback/pb_exact.h"
#define N(x) (sizeof(x)/sizeof *(x))
static void row(const char *s,unsigned k,unsigned a,unsigned n,const u8 *x,const u8 *y,const u8 *z){
    for(unsigned j=0;j<n;j++) printf("%s %u %u %u %u %u\n",s,k,a+j,x[j],y[j],z[j]);
}
#define TABLE(t,k,b) for(unsigned i=0;i<N(t);i++) row(#t,k,t[i].addr,t[i].len,t[i].stock,t[i].patch,b[i].patch)
int main(int argc,char **argv){
    int pal=argc==2 && !strcmp(argv[1],"pal");
    struct vm_patch lab[N(OG_AVCAM)];
    if(!og4_order(lab,OG_AVCAM)) return 1;
    TABLE(OG_CP_TABLES,0,OG_CP_TABLES); TABLE(OG_OUTSZ,0,OG_OUTSZ);
    TABLE(OG_AVCAM,2,lab); TABLE(OG_LIBMPR,3,OG_LIBMPR);
    for(unsigned i=0;i<N(OG_RECS);i++){
        const struct vm_rec *r=OG_RECS+i;
        const u8 *b=pal?r->patch_pal:r->patch_ntsc;
        for(unsigned j=0;j<VM_REC_BYTES;j++) row("record",r->mode,r->offs[j],1,(pal?r->stock_pal:r->stock_ntsc)+j,b+j,b+j);
    }
#define PB(t) t[i].stock,t[i].changed,t[i].changed
    for(unsigned i=0;i<PB_ND;i++) if(pb_data[i].kind) row("pb",2,pb_data[i].off,pb_data[i].len,PB(pb_data));
    for(unsigned i=0;i<N(pb_sites_dec);i++) row("dec",16,pb_sites_dec[i].off,4,PB(pb_sites_dec));
    for(unsigned i=0;i<N(exact_words);i++){
        unsigned a=exact_words[i].off,p=a<pb_pages[1]?0:2;
        const u8 *b=(const u8*)&exact_words[i].value;
        row("geometry",16,a,4,pb_guards[p]+(a-pb_pages[p]),b,b);
    }
}
