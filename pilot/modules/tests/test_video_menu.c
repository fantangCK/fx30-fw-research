#include "../videomodel/pilot_videomodel.c"
#include <assert.h>
#ifndef PILOT_HS_PROFILE_LAB
#include "../videomodel/hs_profile.inc"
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
    for (;region<2;region++) for (int variant=0;variant<5;variant++) {
        int os=variant==1, hs=variant==2 || variant==4; profile57=variant>=3; og_fmt=hs?6:7;
        int mode=os?VM_HDOS:VM_OG4K;
#if PILOT_OG_UNIFIED
        route4=region && hs ? ROUTE_HS50 : ROUTE_BASE;
#endif
        const struct bank *banks[]={&bank_format,os?&bank_fps_hd:hs?&bank_fps_hs:&bank_fps_s,
            os?&bank_hd50:hs?&bank_hs50:&bank_s50,os?&bank_hd25:hs?NULL:&bank_s25,os?&bank_hd24:hs?&bank_hs24:&bank_s24};
#if PILOT_OG50_LAB
        pal50_active=region && mode==VM_OG4K && !profile57;
#endif
        og_codecs=mode==VM_OG4K && !profile57 ? (1u<<6)|(1u<<7) : 0;
        const struct bank *all4k[]={&bank_format,&bank_fps_hs,&bank_fps_s,&bank_hs50,&bank_hs24,&bank_s50,&bank_s25,&bank_s24};
        for (size_t k=0;k<REC_LEN(all4k);k++) seed_bank(all4k[k]);
        for (size_t k=0;k<REC_LEN(banks);k++) if (banks[k]) seed_bank(banks[k]);
        assert(!grey_apply(mode));
        for (size_t k=0;k<REC_LEN(banks);k++) for (size_t i=0;banks[k] && i<7 && banks[k]->row[i].va;i++) {
            const struct bank_row *r=&banks[k]->row[i];
            uintptr_t a=g_appfw+r->va;
            unsigned mask=os?(region?0x0a:0x15):(region?(hs?0x02:0x0a):0x10);
#if PILOT_OG_UNIFIED
            if (region && !hs && !os && mask!=0x0a) mask=0x08;
#endif
            if (profile57) mask=region?(hs?0:0x08):0x10;
            int keep=k==0 ? (mode==VM_OG4K && !profile57 ? (r->value==6u || r->value==7u) : r->value==(os?8u:og_fmt)) : k==1 ? !!(mask&(1u<<r->value)) :
                     profile57 ? (region ? !hs && k==3 : k==4 && (!hs || i==1 || i==3)) :
                     os ? (k!=4 || !region) : hs ?
                     (region ? k==2 && (i==1 || i==3 || i==4) : k==4) :
                     (region ? k==2 || k==3 : k==4);
#if PILOT_OG_UNIFIED
            if (region && !hs && !os && mask!=0x0a && k==2) keep=0;
#endif
#if PILOT_OG_HS200_LAB
            if (region && variant==2 && k==2 && r->value==8) keep=1;
#endif
#if PILOT_OG_HS100_LAB
            if (region && variant==2 && k==2 && r->value==16) keep=1;
#endif
#if PILOT_OG57_HS422_LAB
            if (variant==4 && !region && k==4 && (r->value==16 || r->value==23)) keep=1;
#endif
            assert(rec_equal(a+0x38,g_appfw+r->show,8));
            assert(rec_equal(a+0x78,keep?g_appfw+r->inhibit:(uintptr_t)video_inhibit,8));
        }
        assert(!grey_restore() && !grey_count);
        /* When every PAL HS50 quality is enabled, corrupt the forbidden 60p row. */
#if PILOT_OG_HS100_LAB
        if (region && variant==2) *(uintptr_t *)(g_appfw+banks[1]->row[0].va+0x78)=42;
        else
#endif
        *(uintptr_t *)(g_appfw+banks[2]->row[hs ? 2 : 0].va+0x78)=42;
        if (!hs) *(uintptr_t *)(g_appfw+banks[1]->row[5].va+0x78)=42;
        assert(grey_apply(mode)<0 && !grey_count);
        assert(rec_equal(g_appfw+bank_format.row[0].va+0x78,g_appfw+bank_format.row[0].inhibit,8));
    }
    profile57=0;
#if PILOT_OG50_LAB
    pal50_active=0;
#endif
    og_fmt=7; region=0;
#if PILOT_OG_UNIFIED
    route4=ROUTE_BASE;
#endif
    og_codecs=(1u<<6)|(1u<<7);
    const struct bank *both[]={&bank_format,&bank_fps_s,&bank_fps_hs,&bank_s24,&bank_s25,&bank_s50,&bank_hs24,&bank_hs50};
    for(size_t i=0;i<REC_LEN(both);i++) seed_bank(both[i]);
    assert(!grey_apply(VM_OG4K));
    for (int i=0;i<2;i++) assert(rec_equal(g_appfw+bank_format.row[i].va+0x78,g_appfw+bank_format.row[i].inhibit,8));
    assert(rec_equal(g_appfw+bank_hs24.row[0].va+0x78,g_appfw+bank_hs24.row[0].inhibit,8));
    assert(rec_equal(g_appfw+bank_fps_s.row[2].va+0x78,(uintptr_t)video_inhibit,8));
    assert(!grey_restore()); og_codecs=0;
    const struct bank *si[]={&bank_fps_si,&bank_si60,&bank_si50,&bank_si30,&bank_si25,&bank_si24};
    profile57=1;
    for(region=0;region<=1;region++) {
        for(size_t i=0;i<REC_LEN(si);i++) seed_bank(si[i]);
        og_codecs=(1u<<7)|(1u<<9)|(region ? 0 : 1u<<6);
        assert(!grey_apply(VM_OG4K));
        for(unsigned i=0;i<6;i++) {
            const struct bank_row *r=bank_format.row+i;
            assert(rec_equal(g_appfw+r->va+0x78,(og_codecs&(1u<<r->value)) ? g_appfw+r->inhibit : (uintptr_t)video_inhibit,8));
        }
        for(unsigned i=1;i<REC_LEN(si);i++) {
            const struct bank_row *r=si[i]->row;
            assert(rec_equal(g_appfw+r->va+0x78,i==(region?4u:5u) ? g_appfw+r->inhibit : (uintptr_t)video_inhibit,8));
        }
        assert(!grey_restore() && !grey_count);
    }
    profile57=0; og_codecs=0;
    free((void *)g_appfw); g_appfw=0; g_cell_region=NULL; g_api=NULL;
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
static void test_og_readback(void)
{
    struct og_tracker t={0};
    struct rec_state s={1,6,1,12}; /* PAL HS 50p 150M 420 */
    unsigned both=(1u<<6)|(1u<<7);
#if PILOT_OG_UNIFIED
    route4=og_route(s.region,s.fmt,s.fps,1);
#endif
    assert(og_sample(&t,&s,1,both)==OG_WAIT);
    assert(og_sample(&t,&s,1,both)==OG_CONFIRMED);
    assert(og_sample(&t,&s,1,both)==OG_UNCHANGED);
    s.fmt=7; s.fps=3; s.quality=14;
#if PILOT_OG_UNIFIED
    route4=og_route(s.region,s.fmt,s.fps,1);
#endif
    assert(og_sample(&t,&s,1,both)==OG_WAIT);
    assert(og_sample(&t,&s,1,both)==OG_CONFIRMED);
    assert(og_sample(&t,&s,1,1u<<6)==OG_INVALID);
    assert(og_sample(&t,&s,0,both)==OG_INVALID);
    s.fmt=6; s.fps=1; s.quality=8;
    assert(og_sample(&t,&s,1,both)==OG_INVALID);
    s.fmt=99; assert(og_sample(&t,&s,1,both)==OG_INVALID);
    s=(struct rec_state){0,6,4,17};
    assert(og_sample(&t,&s,0,both)==OG_WAIT);
    assert(og_sample(&t,NULL,0,both)==OG_WAIT);
    assert(og_sample(&t,&s,0,both)==OG_WAIT);
    assert(og_sample(&t,&s,0,both)==OG_CONFIRMED);
    s.fps=2; assert(og_sample(&t,&s,0,both)==OG_INVALID);
}
#if PILOT_OG_INTENT_LAB
static unsigned char card[16];
static size_t used;
static int fail_write;
static PilotStatus rd(const PilotFileApi *f,const char *name,void *buf,size_t cap,size_t *n) {
    (void)f; assert(!strcmp(name,"og.pref")); assert(used<=cap);
    memcpy(buf,card,used); *n=used; return PILOT_STATUS_OK;
}
static PilotStatus wr(const PilotFileApi *f,const char *name,const void *buf,size_t n) {
    (void)f; assert(!strcmp(name,"og.pref")); assert(n<sizeof card);
    if (fail_write==1) return PILOT_STATUS_SYSTEM;
    memcpy(card,buf,n); used=n; if (fail_write==2) card[0]^=1;
    return PILOT_STATUS_OK;
}
static void test_reboot(void) {
    static const PilotFileApi file={.struct_size=sizeof file,.read_bytes=rd,.write_bytes=wr};
    static const PilotApi api={.file=&file}; g_api=&api;
    assert(intent_read()==VM_STOCK && gate_policy==PREF_DISABLED);
    g_opts[2].value=1; change_policy(g_opts+2,NULL); assert(!g_opts[2].value && !used);
    g_opts[1].value=1; change_policy(g_opts+1,NULL); assert(gate_policy==PREF_MANUAL);
    assert(intent_save(VM_OG4K));
    g_opts[2].value=1; change_policy(g_opts+2,NULL);
    assert(intent_read()==VM_OG4K && gate_policy==PREF_AUTO && !boot_resume_state);
    g_opts[1].value=0; change_policy(g_opts+1,NULL);
    assert(!intent_read() && gate_policy==PREF_DISABLED && !g_opts[2].value);
    g_opts[1].value=1; change_policy(g_opts+1,NULL);
    for (int m=VM_OG4K;m<=VM_OG57;m+=2) {
        gate_policy=PREF_MANUAL; assert(intent_save(m)); saved_gate=intent_read(); set_video_standard(1);
        assert(saved_gate==m && pilot_videomodel_mode()==VM_STOCK && g_opts[0].value==0 &&
               g_opts[0].choice_count==5); /* cursor stays on Standard; apply row is explicit */
        assert(strstr(g_opts[0].choices[4],m==VM_OG4K?"4K":"5.7K"));
        native_pending=1; set_video_standard(1); assert(strstr(g_opts[0].choices[4],"Standard")); native_pending=0;
        for(size_t i=0;i<used;i++) { card[i]^=1; assert(intent_read()==VM_STOCK); card[i]^=1; }
        used++; assert(intent_read()==VM_STOCK); used-=2; assert(intent_read()==VM_STOCK);
    }
    gate_policy=PREF_MANUAL; fail_write=1; assert(!intent_save(VM_OG4K)); fail_write=2; assert(!intent_save(VM_OG57));
    fail_write=0; assert(intent_save(VM_HDOS) && intent_read()==VM_STOCK);
    assert(intent_save(VM_OG4K)); g_opts[0].value=0; on_video_mode(&g_opts[0],NULL);
    assert(!saved_gate && !intent_read() && g_opts[0].choice_count==4); g_api=NULL;
}
#endif
int main(void) {
#if PILOT_OG_INTENT_LAB
    test_reboot();
#endif
#if PILOT_OG_UNIFIED
    route4=ROUTE_BASE;
    assert(!video_rate_ok(VM_OG4K,7,1,1));
    assert(!video_quality_ok(VM_OG4K,7,1,&bank_s50,8));
    route4=ROUTE_ORDER;
    assert(video_rate_ok(VM_OG4K,7,1,1) && !video_rate_ok(VM_OG4K,7,1,3));
    assert(!video_quality_ok(VM_OG4K,7,1,&bank_s25,14));
    route4=ROUTE_HS50; pal50_active=1;
#if PILOT_OG_HS100_LAB
    struct rec_state q16={1,6,1,16}; struct og_tracker t16={0};
    assert(video_quality_ok(VM_OG4K,6,1,&bank_hs50,16));
    assert(og_fallback_quality(&bank_hs50)==12);
    assert(og_sample(&t16,&q16,1,1u<<6)==OG_WAIT);
    assert(og_sample(&t16,&q16,1,1u<<6)==OG_CONFIRMED);
    assert(!video_quality_ok(VM_OG4K,6,0,&bank_hs50,16));
    profile57=1; assert(!og_quality(&bank_hs50,16)); profile57=0;
    og_proxy=0; assert(!og_quality(&bank_hs50,16));
    assert(og_sample(&t16,&q16,1,1u<<6)==OG_INVALID); og_proxy=1;
#else
    assert(!video_quality_ok(VM_OG4K,6,1,&bank_hs50,16));
#endif
#if PILOT_OG_HS200_LAB
    assert(video_quality_ok(VM_OG4K,6,1,&bank_hs50,8));
    struct og_tracker track={0}; struct rec_state hs={1,6,1,8};
    assert(!hs50_blocked(&hs));
    assert(og_sample(&track,&hs,1,1u<<6)==OG_WAIT);
    assert(og_sample(&track,&hs,1,1u<<6)==OG_CONFIRMED);
    assert(!video_quality_ok(VM_OG4K,6,0,&bank_hs50,8));

    profile57=1; assert(!og_quality(&bank_hs50,8)); profile57=0;
    og_proxy=0; route4=ROUTE_BASE;
    assert(hs50_blocked(&hs));
    assert(!video_quality_ok(VM_OG4K,6,1,&bank_hs50,8));
    assert(og_sample(&track,&hs,1,1u<<6)==OG_INVALID);
    og_proxy=1; route4=ROUTE_HS50;
#else
    assert(!video_quality_ok(VM_OG4K,6,1,&bank_hs50,8));
#endif
    assert(video_quality_ok(VM_OG4K,6,1,&bank_hs50,12));
    pal50_active=0;
#endif
    test_og_readback();
    test_partial();
    /* A synchronous native callback must never block behind its own transition. */
    assert(!pthread_mutex_lock(&g_state_lock));
    g_opts[0].value=VM_OG4K;
    on_video_mode(&g_opts[0],NULL);
    assert(!g_busy && g_mode==VM_STOCK && g_opts[0].value==VM_STOCK);
    pthread_mutex_unlock(&g_state_lock);
#if !PILOT_OG57_LAB
    assert(transition_locked(VM_OG57)==-95 && g_mode==VM_STOCK);
#else
    /* Missing device cells must still reject the request after the build gate. */
    assert(pipeline_locked(VM_OG57)==-77 && g_mode==VM_STOCK);
#endif
    static const PilotApi mock_api={0}; g_api=&mock_api;
    native_pending=1;
    set_video_standard(1);
    assert(pilot_videomodel_mode()==-1 && g_opts[0].value==4 && g_opts[0].choice_count==5);
    assert(transition_locked(VM_OG57)==-92 && native_pending);
    assert(transition_locked(VM_STOCK)==-92 && native_pending); /* monitor cannot restore */
    g_mode=VM_OG4K;
    assert(pilot_videomodel_mode()==VM_OG4K);
#if PILOT_OG57_LAB
    assert(pipeline_locked(VM_OG57)==-86 && g_mode==VM_OG4K);
#endif
    native_pending=0; g_mode=VM_STOCK; set_video_standard(1);
    profile57=1;
    assert(og_rate(9,0,4) && og_rate(9,1,3) && !og_rate(9,0,2) && !og_rate(9,1,1));
    assert(og_quality(&bank_si24,6) && og_quality(&bank_si25,5) && !og_quality(&bank_si30,3));
#if PILOT_OG57_HS422_LAB
    for(unsigned q=0;q<32;q++) assert(og_quality(&bank_hs24,q)==(q==16 || q==17 || q==23 || q==24));
    struct og_tracker hs57={0};
    struct rec_state row57={0,6,4,23};
    assert(og_sample(&hs57,&row57,0,og57_codecs(0))==OG_WAIT);
    assert(og_sample(&hs57,&row57,0,og57_codecs(0))==OG_CONFIRMED);
    row57.quality=16; assert(og_sample(&hs57,&row57,0,og57_codecs(0))==OG_WAIT);
    assert(og_sample(&hs57,&row57,0,og57_codecs(0))==OG_CONFIRMED);
    row57.quality=27; assert(og_sample(&hs57,&row57,0,og57_codecs(0))==OG_INVALID);
    assert(!(og57_codecs(1)&(1u<<6)) && !og_quality(&bank_hs50,16));
#else
    for(unsigned q=0;q<32;q++) assert(og_quality(&bank_hs24,q)==(q==17 || q==24));
#endif
    assert(og_rate(6,0,4) && og_rate(7,0,4) && og_rate(7,1,3));
    assert(!og_rate(6,1,3) && !og_rate(7,1,1) && !og_rate(7,0,2));
    profile57=0;
    test_grey();
    test_hs();
    assert(!video_rate_ok(VM_HDOS,8,2,0) && video_inhibit());
    assert(!video_quality_ok(VM_OG4K,7,0,&bank_s24,14));
    assert(!video_quality_ok(VM_HDOS,8,1,&bank_hd25,28));
#ifndef PILOT_HS_PROFILE_LAB
    assert(hs_access(1)==-6 && hs_access(0)==-6);
#endif
    assert(rec24_ok(16) && rec24_ok(18) && rec24_ok(22) && !rec24_ok(14));
    assert(rec25_ok(14) && rec25_ok(18) && rec25_ok(22) && !rec25_ok(16));
    assert(!rec24_ok(9) && !rec25_ok(9));
    assert(REC_LEN(g_opts)==(PILOT_OG_INTENT_LAB ? 5 : 3) && !strcmp(g_opts[0].label,"Video Mode"));
    assert(g_opts[0].kind==PILOT_UI_OPT_ENUM && g_opts[0].choice_count==4);
    assert(g_opts[0].on_change==on_video_mode);
    PilotUiOption *pipeline=&g_opts[REC_LEN(g_opts)-2];
    video_diagnostic(pipeline,NULL); assert(!strcmp(pipeline->action_text,"Standard"));
    pthread_mutex_lock(&g_state_lock); video_diagnostic(pipeline,NULL);
    assert(!strcmp(pipeline->action_text,"Busy")); pthread_mutex_unlock(&g_state_lock);
    assert(!strcmp(g_opts[0].choices[0],"Standard"));
    assert(!strcmp(g_opts[0].choices[1],"4K Open Gate"));
    assert(!strcmp(g_opts[0].choices[2],"5.7K Open Gate (Test)"));
    assert(!strcmp(g_opts[0].choices[3],"HD Oversampling"));
    g_mode=VM_OG4K; set_video_standard(0);
    assert(g_opts[0].value==VM_OG4K);
    g_mode=VM_HDOS; set_video_standard(1);
    assert(g_opts[0].value==3);
    g_mode=VM_OG57; set_video_standard(1);
    assert(g_opts[0].value==2);
    g_mode=VM_STOCK; set_video_standard(UINT32_MAX);
    assert(g_opts[0].value==VM_STOCK);
    assert(!strcmp(hs_menu[1].label,"200M 4:2:0 10bit"));
    puts("OK: video menu enum and state synchronization");
}
