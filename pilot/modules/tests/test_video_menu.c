#include "../opengate/pilot_opengate.c"
#include <assert.h>
#ifndef PILOT_HS_PROFILE_LAB
#include "../opengate/hs_profile.inc"
#endif
static void test_hs(void) {
    unsigned char page[4096]={0};
    for (unsigned i=0;i<6;i++) {
        memcpy(page+hs_offset(i)+32,hs_keys+i,4);
        memcpy(page+hs_offset(i)+172,hs_rates[0],24);
    }
    assert(hs_classify(page)==0);
    assert(hs_commit(page,1)==1 && hs_commit(page,1)==1);
    assert(hs_commit(page,0)==0 && hs_classify(page)==0);
    memcpy(page+hs_offset(1)+172,hs_rates[1],24);
    assert(hs_commit(page,1)<0 && !memcmp(page+hs_offset(0)+172,hs_rates[0],24));
    memcpy(page+hs_offset(1)+172,hs_rates[0],24);
    page[hs_offset(2)+32]^=1;
    assert(hs_commit(page,1)<0);
    page[hs_offset(2)+32]^=1;
    page[hs_offset(5)+172]^=1;
    assert(hs_commit(page,1)<0);
    struct rec_state c={1,6,1,26};
    assert(hs_context(&c)); c.fps=0; assert(!hs_context(&c));
    c.region=0; assert(hs_context(&c)); c.quality=9; assert(!hs_context(&c));
    assert(!bank_item(&bank_hs50,9));
}
static PilotStatus read_fixture(uintptr_t a, void *out, size_t len)
{
    memcpy(out,(void *)a,len);
    return PILOT_STATUS_OK;
}
static void seed_bank(const struct bank *b)
{
    uintptr_t a=g_appfw+b->parent;
    *(uint32_t *)(a+0x64)=b->pid;
    *(uint32_t *)(a+0x54)=b->count;
    *(uintptr_t *)(a+0x58)=g_appfw+b->rows;
    *(uintptr_t *)(a+0x78)=g_appfw+b->get;
    *(uintptr_t *)(a+0x80)=g_appfw+b->set;
    *(uintptr_t *)(a+0xa8)=g_appfw+b->inhibit;
    for (size_t i=0;i<REC_LEN(b->row) && b->row[i].va;i++) {
        const struct bank_row *r=&b->row[i]; a=g_appfw+r->va;
        *(uint32_t *)(a+0x40)=r->value;
        *(uint32_t *)(a+0x44)=b->pid;
        *(uintptr_t *)(a+0x38)=g_appfw+r->show;
        *(uintptr_t *)(a+0x78)=g_appfw+r->inhibit;
    }
}
static void test_grey(void)
{
    static const PilotApi api={.memory_read=read_fixture};
    g_api=&api;
    g_appfw=(uintptr_t)calloc(1,0x4500000); assert(g_appfw);
    uint32_t region=0; g_cell_region=&region;
    for (;region<2;region++) for (int variant=0;variant<3;variant++) {
        int os=variant==1, hs=variant==2; og_fmt=hs?6:7;
        int mode=os?VM_HDOS:VM_OG4K;
        const struct bank *banks[]={&bank_format,os?&bank_fps_hd:hs?&bank_fps_hs:&bank_fps_s,
            os?&bank_hd50:hs?&bank_hs50:&bank_s50,os?&bank_hd25:hs?NULL:&bank_s25,os?&bank_hd24:hs?&bank_hs24:&bank_s24};
        for (size_t k=0;k<REC_LEN(banks);k++) if (banks[k]) seed_bank(banks[k]);
        assert(!grey_apply(mode));
        for (size_t k=0;k<REC_LEN(banks);k++) for (size_t i=0;banks[k] && i<7 && banks[k]->row[i].va;i++) {
            const struct bank_row *r=&banks[k]->row[i];
            uintptr_t a=g_appfw+r->va;
            unsigned mask=os?(region?0x0a:0x15):(region?(hs?0x02:0x0a):0x10);
            int keep=k==0 ? r->value==(os?8u:og_fmt) : k==1 ? !!(mask&(1u<<r->value)) :
                     os ? (k!=4 || !region) : hs ?
                     (region ? k==2 && (i==1 || i==3 || i==4) : k==4 && (i==1 || i==3 || i==4)) :
                     (region ? k==2 || k==3 : k==4);
            assert(rec_equal(a+0x38,g_appfw+r->show,8));
            assert(rec_equal(a+0x78,keep?g_appfw+r->inhibit:(uintptr_t)video_inhibit,8));
        }
        assert(!grey_restore() && !grey_count);
        *(uintptr_t *)(g_appfw+banks[2]->row[0].va+0x78)=42;
        if (!hs) *(uintptr_t *)(g_appfw+banks[1]->row[5].va+0x78)=42;
        assert(grey_apply(mode)<0 && !grey_count);
        assert(rec_equal(g_appfw+bank_format.row[0].va+0x78,g_appfw+bank_format.row[0].inhibit,8));
    }
    og_fmt=7; free((void *)g_appfw); g_appfw=0; g_cell_region=NULL; g_api=NULL;
}
static uint8_t image[2];
static int fault,attempts;
static PilotStatus fake_read(uint64_t a,void *out,size_t n) {
    assert(a<2 && n==1);
    if (fault==2 && attempts==2) { fault=0; return PILOT_STATUS_SYSTEM; }
    memcpy(out,image+a,n); return PILOT_STATUS_OK;
}
static PilotStatus fake_write(uint64_t a,const void *in,size_t n) {
    assert(a<2 && n==1); ++attempts;
    memcpy(image+a,in,n);
    if (attempts==2 && fault==3) image[a]=7;
    return attempts==2 && fault==1 ? PILOT_STATUS_SYSTEM : PILOT_STATUS_OK;
}
static void test_partial(void) {
    static const PilotCpMemApi mock={.read=fake_read,.write=fake_write};
    static const PilotApi api0={0};
    const PilotApi *prev=g_api; const PilotCpMemApi *old=cp;
    cp=&mock; g_api=&api0;
    const uint8_t zero=0,one=1;
    const struct vm_patch set[]={{0,1,&zero,&one},{1,1,&zero,&one}};
    int already=0;
    for(int f=1;f<=3;f++) {
        attempts=0; fault=f;
        assert(cp_patch_set(set,2,1,&already)==(f==3 ? -93 : -13));
        assert(image[0]==0 && image[1]==(f==3 ? 7 : 0));
    }
    attempts=0; assert(cp_patch_set(set,2,1,&already)==-12 && !attempts);
    cp=old; g_api=prev;
}
int main(void) {
    test_partial();
    /* A synchronous native callback must never block behind its own transition. */
    assert(!pthread_mutex_lock(&g_state_lock));
    on_apply(&g_opts[1],(void *)&og_ntsc);
    on_apply(&g_opts[3],(void *)&os_ntsc);
    assert(!g_busy && g_mode==VM_STOCK);
    pthread_mutex_unlock(&g_state_lock);
    assert(transition_locked(VM_OG57)==-95 && g_mode==VM_STOCK);
    profile57=1;
    assert(og_rate(6,0,4) && og_rate(7,0,4) && og_rate(7,1,3));
    assert(!og_rate(6,1,3) && !og_rate(7,1,1) && !og_rate(7,0,2));
    profile57=0;
    test_grey();
    test_hs();
    assert(REC_LEN(g_opts)==4 && !strcmp(g_opts[1].label,"4K Open Gate"));
    assert(!video_rate_ok(VM_HDOS,2,0) && video_inhibit());
    assert(!video_quality_ok(VM_OG4K,0,&bank_s24,14));
    assert(!video_quality_ok(VM_HDOS,1,&bank_hd25,28));
#ifndef PILOT_HS_PROFILE_LAB
    assert(hs_access(1)==-6 && hs_access(0)==-6);
#endif
    assert(!strcmp(g_opts[2].label,"5.7K Open Gate (Beta)"));
    video_language(1);
    assert(!strcmp(g_opts[3].label,"1080P超采"));
    video_language(0);
    assert(!strcmp(g_opts[3].label,"HD Oversampling"));
    assert(!strcmp(hs_menu[1].label,"200M 4:2:0 10bit"));
    assert(rec24_ok(16) && rec24_ok(18) && rec24_ok(22) && !rec24_ok(14));
    assert(rec25_ok(14) && rec25_ok(18) && rec25_ok(22) && !rec25_ok(16));
    assert(!rec24_ok(9) && !rec25_ok(9));
    assert(!strcmp(g_opts[0].label,"Standard") && !g_opts[0].user);
    for (unsigned r=0; r<3; ++r) {
        set_video_standard(r);
        assert(g_opts[1].user == (r==0 ? &og_ntsc : r==1 ? &og_pal : NULL));
        assert(g_opts[2].user == (r==0 ? &beta_ntsc : r==1 ? &beta_pal : NULL));
        assert(g_opts[3].user == (r==0 ? &os_ntsc : r==1 ? &os_pal : NULL));
        for (int i=1; i<=3; ++i) {
            assert(g_opts[i].on_change == (r<2 ? on_apply : NULL));
            assert(!strcmp(g_opts[i].action_text,"OFF"));
        }
        g_mode=VM_OG4K; set_video_standard(r);
        assert(!strcmp(g_opts[1].action_text,"ON") && !strcmp(g_opts[3].action_text,"OFF"));
        g_mode=VM_OG57; set_video_standard(r);
        assert(!strcmp(g_opts[2].action_text,"ON") && !strcmp(g_opts[3].action_text,"OFF"));
        g_mode=VM_HDOS; set_video_standard(r);
        assert(!strcmp(g_opts[3].action_text,"ON") && !strcmp(g_opts[1].action_text,"OFF"));
        g_mode=VM_STOCK;
    }
    puts("OK: video menu NTSC, PAL, unknown");
}
