#define _GNU_SOURCE
#include <assert.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
static uint8_t image[0x1000000];
static int calls,short_at,foreign_at,fail_back,bad_map;
static size_t store(void *dst,const void *src,size_t n){
    if ((uintptr_t)dst>=(uintptr_t)image && (uintptr_t)dst<(uintptr_t)(image+sizeof image)) {
        ++calls;
        if(calls==short_at) n=4;
        if(calls==fail_back) return 0;
        if(calls==foreign_at) { *(uint8_t*)dst=0xee; return n; }
    }
    memcpy(dst,src,n);
    return n;
}
static void *mapping(size_t n,off_t a){
    size_t off=a-0x401000000UL;
    assert(off+n<=sizeof image);
    return bad_map?MAP_FAILED:image+off;
}
static uint8_t mpr[0x400000], cpbuf[0x2200000];
static int mpr_calls,short_mpr,cp_calls,cp_error,read_error;
static ssize_t fake_write(int fd,const void *src,size_t n,off_t dst){
    assert(fd==7 && (uintptr_t)dst>=(uintptr_t)mpr && (uintptr_t)dst+n<=(uintptr_t)(mpr+sizeof mpr));
    if (++mpr_calls==short_mpr) n=1;
    memcpy((void*)dst,src,n);
    return n;
}
#define OG_HOST_LIBMPR mpr_image
static uint8_t *mpr_image=mpr;
#define pwrite fake_write
#define open(...) 7
#define close(fd) ((void)(fd))
#define mmap(p,n,prot,flags,fd,a) mapping(n,a)
#define munmap(p,n) ((void)(p))
#define AV_STORE store
#define memcpy(d,s,n) ((void)store(d,s,n))
#include "../videomodel/pilot_videomodel.c"
#undef memcpy
static void seed_si(void){
    for(size_t i=0;i<REC_LEN(OG_SI_AV);i++) memcpy(image+OG_SI_AV[i].addr,OG_SI_AV[i].stock,OG_SI_AV[i].len);
    for(size_t i=0;i<REC_LEN(OG_SI_AV_GUARDS);i++) memcpy(image+OG_SI_AV_GUARDS[i].addr,OG_SI_AV_GUARDS[i].stock,OG_SI_AV_GUARDS[i].len);
}
static void seed(void){
    for(size_t i=0;i<REC_LEN(OG_AVCAM);i++) memcpy(image+OG_AVCAM[i].addr,OG_AVCAM[i].stock,OG_AVCAM[i].len);
    for(size_t i=0;i<REC_LEN(OG_AVCAM_GUARDS);i++) memcpy(image+OG_AVCAM_GUARDS[i].addr,OG_AVCAM_GUARDS[i].stock,OG_AVCAM_GUARDS[i].len);
    seed_si();
    calls=short_at=foreign_at=fail_back=bad_map=0;
}
static PilotStatus get(uint64_t a,void *dst,size_t n){
    assert(a+n<=sizeof cpbuf);
    if (read_error) return PILOT_STATUS_IO;
    memcpy(dst,cpbuf+a,n);
    return PILOT_STATUS_OK;
}
static PilotStatus put(uint64_t a,const void *src,size_t n){
    assert(a+n<=sizeof cpbuf);
    memcpy(cpbuf+a,src,n);
    return ++cp_calls==cp_error ? PILOT_STATUS_IO : PILOT_STATUS_OK;
}
static void word(unsigned a,unsigned v){ memcpy(cpbuf+a,&v,4); }
#define SEED(buf,t) for(size_t i=0;i<REC_LEN(t);i++){assert(t[i].addr+t[i].len<=sizeof buf);memcpy(buf+t[i].addr,t[i].stock,t[i].len);}
static int pb_calls,pb_fail;
int pilot_playback_v1(int command){
    assert(command==0 || command==2);
    ++pb_calls;
    return pb_fail ? -1 : command;
}
static void layers(void){
    static const PilotCpMemApi mem={.struct_size=sizeof mem,.read=get,.write=put};
    cp=&mem;
    seed();
    SEED(cpbuf,OG_CP_TABLES); SEED(cpbuf,OG_OUTSZ); SEED(cpbuf,OG_OUTSZ_GUARDS);
    SEED(cpbuf,OG_LCD); SEED(cpbuf,OG_LCD_GUARDS);
#if PILOT_OG57_LCD_LAB
    profile57=1;
    assert(!lcd57_preflight() && !cp_calls && !pb_calls);
    cpbuf[OG_LCD_GUARDS[0].addr]^=1;
    assert(lcd57_preflight()==-61 && !cp_calls);
    cpbuf[OG_LCD_GUARDS[0].addr]^=1;
    cpbuf[OG_LCD[0].addr]^=1;
    assert(lcd57_preflight()<0 && !cp_calls);
    cpbuf[OG_LCD[0].addr]^=1;
    int already=0;
    cp_error=7;
    assert(lcd_layer(1,&already)==-13 && !lcd57_preflight());
    cp_error=0;
    assert(lcd_layer(1,&already)==1 && lcd57_preflight()<0);
    for(size_t i=0;i<REC_LEN(OG_LCD);i++)
        assert(!memcmp(cpbuf+OG_LCD[i].addr,OG_LCD[i].patch,OG_LCD[i].len));
    assert(lcd_layer(0,&already)==1 && !lcd57_preflight() && !pb_calls);
    profile57=0; cp_calls=0;
#endif
    SEED(mpr,OG_LIBMPR); SEED(mpr,OG_LIBMPR_GUARDS);
    SEED(mpr,OG_SI_MPR); SEED(mpr,OG_SI_MPR_GUARDS);
    word(0x13bd0d8,0x200000); word(0x200690,0x210000);
    word(0x210004,VM_N_RECS); word(0x210008,0x220000); word(0x210010,0x230000);
    for(int i=0;i<VM_N_RECS;i++) {
        word(0x220000+4*i,OG_RECS[i].mode);
        for(int j=0;j<VM_REC_BYTES;j++) cpbuf[0x230000+i*VM_REC_SIZE+OG_RECS[i].offs[j]]=OG_RECS[i].stock_pal[j];
    }
    read_error=1; assert(og_layers(1)<0 && !calls && !cp_calls && !mpr_calls); read_error=0;
    image[OG_AVCAM[0].addr]^=1;
    assert(og_layers(1)==-42 && !calls && !cp_calls && !mpr_calls);
    seed(); assert(!check_og_source(1));
    cp_error=REC_LEN(OG_CP_TABLES)+2;
    assert(og_layers(1)==-33 && !og4_fault && !check_og_source(1));
    short_mpr=5;
    assert(og_layers(1)==-53 && !og4_fault && !check_og_source(1));
    assert(!og_layers(1) && !check_og_source(0));
    short_mpr=mpr_calls+3;
    assert(og_layers(0)==-53 && !og4_fault && !check_og_source(0));
    g_mode=VM_OG4K; g_appfw=1;
    pb_fail=1;
    assert(pipeline_locked(VM_STOCK)<0 && pb_calls==1 && og4_fault && !check_og_source(0));
    assert(transition_locked(VM_STOCK)==-45 && pb_calls==1);
    og4_fault=0; pb_fail=0; /* simulate a fresh verified active session */
    assert(!pipeline_locked(VM_STOCK) && pb_calls==2 && !check_og_source(1));
    assert(!pipeline_locked(VM_STOCK) && pb_calls==2);
    g_appfw=0;
    profile57=1; g_screen=1;
    SEED(cpbuf,OG57_CP); SEED(cpbuf,OG57_OUT); SEED(cpbuf,OG57_GUARDS);
    SEED(image,OG57_AV); SEED(image,OG57_AV_GUARDS);
    SEED(mpr,OG57_MPR); SEED(mpr,OG57_MPR_GUARDS);
    for(int pal=0;pal<=1;pal++) {
        for(int i=0;i<VM_N_RECS;i++) {
            const struct vm_rec *r=OG57_RECS+i;
            word(0x220000+4*i,r->mode);
            for(int j=0;j<VM_REC_BYTES;j++) cpbuf[0x230000+i*VM_REC_SIZE+r->offs[j]]=(pal?r->stock_pal:r->stock_ntsc)[j];
        }
        calls=cp_calls=mpr_calls=cp_error=short_mpr=0;
        assert(!check_og_source(1) && !calls && !cp_calls && !mpr_calls);
        short_mpr=5; /* S-I comb row, after AV and CP were committed */
        assert(og_layers(1)==-53 && !check_og_source(1));
        assert(!og_layers(1) && !check_og_source(0));
        assert(!og_layers(0) && !check_og_source(1));
    }
    profile57=0;
    puts("OK: PAL/NTSC OG57 CP + records + output + AV + MPR + LCD; S-I short write rollback");
}
int main(void){
    static const PilotApi api={0}; g_api=&api;
#if PILOT_OG_UNIFIED
    assert(og_route(1,6,1,1)==ROUTE_HS50 && og_route(1,7,1,1)==ROUTE_ORDER);
    assert(og_route(1,7,3,1)==ROUTE_BASE && og_route(0,6,4,1)==ROUTE_BASE);
    assert(og_route(1,6,1,0)==ROUTE_BASE && og_route(1,7,1,0)==ROUTE_BASE);
    int done=0;
    route4=ROUTE_HS50; pal50_active=1;
    for(size_t i=0;i<REC_LEN(OG50_AV);i++) memcpy(image+OG50_AV[i].addr,OG50_AV[i].stock,OG50_AV[i].len);
    for(size_t i=0;i<REC_LEN(OG50_GUARDS);i++) memcpy(image+OG50_GUARDS[i].addr,OG50_GUARDS[i].stock,OG50_GUARDS[i].len);
    seed_si();
    static const uint8_t hs50_order[16]={0x77,0x04,0x00,0x00,0x86,0x04,0x00,0x00,0x74,0x04,0x00,0x00,0x7a,0x04,0x00,0x00};
    assert(patch_avcam(1,&done)==1 && !memcmp(image+0x3926e8,hs50_order,16));
    assert(patch_avcam(0,&done)==1);
    route4=ROUTE_BASE; pal50_active=0; seed();
    static const uint8_t base_order[16]={0x77,0x04,0x00,0x00,0x86,0x04,0x00,0x00,0x74,0x04,0x00,0x00,0x7a,0x04,0x00,0x00};
    assert(patch_avcam(1,&done)==1 && !memcmp(image+0x3926e8,base_order,16));
    assert(patch_avcam(0,&done)==1);
    route4=ROUTE_ORDER;
    assert(!route_matches(7,1,3) && route_matches(7,1,1));
#endif
    profile57=1;
    SEED(image,OG57_AV); SEED(image,OG57_AV_GUARDS);
    SEED(mpr,OG57_MPR); SEED(mpr,OG57_MPR_GUARDS);
    int was=0; calls=mpr_calls=0;
    image[0x396710]^=1; /* PAL S-I descriptor key */
    assert(patch_avcam(1,&was)==-44 && !calls); image[0x396710]^=1;
    og4_probe=1;
    assert(!patch_avcam(1,&was) && !was && !calls);
    assert(!patch_libmpr(1,&was) && !was && !mpr_calls);
    og4_probe=0;
    assert(patch_avcam(1,&was)==1 && patch_libmpr(1,&was)==1);
    assert(rd32(mpr+0x2cb214)==0x0f001680);
    /* 5.7K HEVC 422 comb 7 / descriptors 406 and 537 / profile sizes.
     * Both sampling modes share the verified 4K order, not the 4K raster. */
    assert(rd32(mpr+0x2cb1e4)==0x0f001680);
    const uint32_t order57[]={0x477,0x486,0x474,0x47a};
    assert(!memcmp(image+0x3926e8,order57,sizeof order57));
    assert(rd32(image+0x3c41ec)==0x0f001680 && rd32(image+0x3c4298)==9764);
    assert(rd32(image+0x3cc4ec)==0x0f001680);
    assert(rd32(image+0x392758+406*0x90+0x28)==101702);
    assert(rd32(image+0x392758+537*0x90+0x28)==101705);
    assert(rd32(image+0x396766)==0x0f001680 && rd32(image+0x3967f6)==0x0f001680);
    assert(rd32(image+0x3b1aec)==0x0f001680 && image[0x3b1b8f]==61);
    assert(rd32(image+0x3c4498)==9764 && rd32(image+0x3ab09c)==9764);
    assert(patch_libmpr(0,&was)==1 && patch_avcam(0,&was)==1);
    for(size_t i=0;i<REC_LEN(OG57_AV);i++) assert(!memcmp(image+OG57_AV[i].addr,OG57_AV[i].stock,OG57_AV[i].len));
    for(size_t i=0;i<REC_LEN(OG57_MPR);i++) assert(!memcmp(mpr+OG57_MPR[i].addr,OG57_MPR[i].stock,OG57_MPR[i].len));
    profile57=0; calls=mpr_calls=0;
    layers();
    int al=0;
    uint8_t *first=image+OG_AVCAM[0].addr;
    seed(); short_at=1;
    assert(patch_avcam(1,&al)==-43);
    assert(!memcmp(first,OG_AVCAM[0].stock,16));
    seed(); assert(patch_avcam(1,&al)==1 && !al);
    calls=0; assert(!patch_avcam(1,&al) && al && !calls);
    const uint32_t other[]={
#if PILOT_OG4_ORDER_LAB
        0x486,0x474,0x477,0x47a
#else
        0x477,0x486,0x474,0x47a
#endif
    };
    uint8_t own[16]; memcpy(own,first,16); memcpy(first,other,16);
    assert(patch_avcam(0,&al)==-42 && patch_avcam(1,&al)==-42 && !calls);
    memcpy(first,own,16);
    short_at=1; assert(patch_avcam(0,&al)==-43);
    assert(!patch_avcam(1,&al) && al);
    assert(patch_avcam(0,&al)==1 && !al);
    calls=0; assert(!patch_avcam(0,&al) && al && !calls);
    bad_map=1; assert(patch_avcam(1,&al)==-41 && !calls);
    seed(); first[0]^=1; assert(patch_avcam(1,&al)==-42 && !calls);
    seed(); memcpy(first,OG_AVCAM[0].patch,16); assert(patch_avcam(1,&al)==-42 && !calls);
    seed(); image[OG_AVCAM_GUARDS[0].addr]^=1; assert(patch_avcam(0,&al)==-44 && !calls);
    seed(); short_at=1; fail_back=2;
    assert(patch_avcam(1,&al)==-45 && og4_fault && pilot_videomodel_mode()<0);
    assert(!rec_context());
    og4_fault=0; /* fresh process for the next independent fixture */
    seed(); foreign_at=3; assert(patch_avcam(1,&al)==-45);
    assert(image[OG_AVCAM[2].addr]==0xee && !memcmp(first,OG_AVCAM[0].stock,16));
    assert(transition_locked(VM_STOCK)==-45);
    puts("OK: mapped 4K AV transaction");
}
