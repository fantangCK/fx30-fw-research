#include "pilot_ui.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "../common/fx30_abi.h"
/* Mock only the camera boundary, exercise the production option callbacks. */
static unsigned mode=1, expo=1, region=1, proxy=1, fmt=7, fps=3, quality=18, writes, blocked;
static int og4_fault, g_busy, g_mode, corrupt, reject;
static pthread_mutex_t g_state_lock=PTHREAD_MUTEX_INITIALIZER;
enum { VM_STOCK, VM_OG4K, VM_HDOS, FX_REGION_PTR, FX_EXPO_SMS_PTR, FX_PROXY_GET, FX_FMT_GET=0x1de69f4 };
static uintptr_t g_appfw=1;
static uintptr_t find_so_base(const char *name) { (void)name; return 1; }
static const PilotApi *g_api;
static unsigned fx_region(void) { return region; }
static const unsigned *read_mode(void) { return &mode; }
static const unsigned *read_expo(void) { return &expo; }
typedef const unsigned *(*cell_fn)(void);
static cell_fn fx_ptr(unsigned id) { return id==FX_EXPO_SMS_PTR ? read_expo : read_mode; }
typedef unsigned (*get_fn)(void);
typedef void (*set_fn)(unsigned);
static get_fn fx_get(unsigned id);
static set_fn fx_set(unsigned id);
static void toast(const char *msg) { assert(msg); }
#define fx_check_anchors(api, base, anchors, n) ((void)(anchors), !corrupt)
#include "../videomodel/recording.inc"
static int og_rate(unsigned f,unsigned r,unsigned v) {
    return f==7 && (r ? v==1 || v==3 : v==4);
}
static int og_quality(const struct bank *b,unsigned v) { return bank_item(b,v)!=NULL; }
#include "../videomodel/native_profile.inc"
static unsigned get_fmt(void) { return fmt; }
static unsigned get_fps(void) { return fps; }
static unsigned get_quality(void) { return quality; }
static unsigned get_proxy(void) { return proxy; }
static unsigned show(void) { return 1; }
static unsigned inhibit(void) { return blocked; }
static get_fn fx_get(unsigned id)
{
    if (id == FX_FMT_GET) return get_fmt;
    if (id == FX_PROXY_GET) return get_proxy;
    if (id == bank_fps_si.get || id == bank_fps_hs.get || id == bank_fps_s.get || id == bank_fps_hd.get) return get_fps;
    if (id == bank_si24.get || id == bank_si25.get || id == bank_hs24.get || id == bank_s24.get || id == bank_s25.get || id == bank_s50.get || id == bank_hd50.get || id == bank_hd25.get || id == bank_hd24.get) return get_quality;
    if (id == 0x1e34708 || id == 0x1e33954) return show;
    const struct bank *rates_to_show[]={&bank_fps_s,&bank_fps_hd};
    for (unsigned i=0;i<2;i++) for(unsigned j=0;j<7;j++)
        if(id==rates_to_show[i]->row[j].show) return show;
    return inhibit;
}
static void write_quality(unsigned v) { ++writes; if (!reject) quality=v; }
static void write_fps(unsigned v) { ++writes; fps=v; quality=fmt==8?25:(v==3 || v==4)?18:13; }
static void write_format(unsigned v) { ++writes; fmt=v; fps=region?6:5; quality=25; }
static set_fn fx_set(unsigned id)
{
    if (id==bank_format.set) return write_format;
    if (id==bank_fps_hd.set) return write_fps;
    if (id == bank_fps_s.set) return write_fps;
    assert(id == bank_hs24.set || id == bank_s25.set || id == bank_hd50.set);
    return write_quality;
}
static PilotStatus mock_read(uintptr_t a, void *out, size_t len)
{
    const struct bank *banks[] = {&bank_format,&bank_fps_si,&bank_si24,&bank_si25,&bank_fps_hs,&bank_hs24,&bank_fps_s,&bank_fps_hd,&bank_s24,&bank_s25,&bank_hd50,&bank_hd25,&bank_hd24,&bank_s50};
    a -= g_appfw;
    for (size_t j=0;j<REC_LEN(banks);++j) {
        const struct bank *b=banks[j];
#define FIELD(addr,val) if (a==(addr)) { uint64_t x=(val); memcpy(out,&x,len); return PILOT_STATUS_OK; }
        FIELD(b->parent+0x64,b->pid); FIELD(b->parent+0x54,b->count);
        FIELD(b->parent+0x58,g_appfw+b->rows); FIELD(b->parent+0x78,g_appfw+b->get);
        FIELD(b->parent+0x80,g_appfw+b->set); FIELD(b->parent+0xa8,g_appfw+b->inhibit);
        for (size_t i=0;i<7 && b->row[i].va;++i) {
            const struct bank_row *r=b->row+i;
            FIELD(r->va+0x40,r->value); FIELD(r->va+0x44,b->pid); FIELD(r->va+0x22,1);
            FIELD(r->va+0x38,g_appfw+r->show); FIELD(r->va+0x78,g_appfw+r->inhibit);
        }
#undef FIELD
    }
    return PILOT_STATUS_RANGE;
}
#if PILOT_OG57_HS_LAB
/* Use independent per-format target cells, including stale hidden rates. */
static unsigned og_fmt, recovery57, target_fps, target_q, reject_fmt;
static unsigned test_rate(void) { return target_fps; }
static unsigned test_quality(void) { return target_q; }
static void set_rate(unsigned v) { target_fps=v; }
static void set_quality(unsigned v) { target_q=v; }
static void orig_fmt_set(unsigned v) { if (!reject_fmt) fmt=v; }
static void vlog(const char *s) { (void)s; assert(0); }
static get_fn target_get(unsigned id) {
    if (id==FX_FMT_GET) return get_fmt;
    if (id==bank_fps_si.get || id==bank_fps_hs.get || id==bank_fps_s.get) return test_rate;
    return test_quality;
}
static set_fn target_set(unsigned id) {
    if (id==bank_fps_si.set || id==bank_fps_hs.set || id==bank_fps_s.set) return set_rate;
    assert(id==bank_hs24.set); return set_quality;
}
#define fx_get target_get
#define fx_set target_set
#include "../videomodel/og57_switch.inc"
#undef fx_get
#undef fx_set
static void test_og57_switch(void) {
    native_saved.region=region=0; og_fmt=fmt=7; target_fps=0; target_q=16;
    reject_fmt=1;
    assert(!og57_select(6,0) && fmt==7 && target_fps==0 && target_q==16 && !recovery57);
    reject_fmt=0;
#if PILOT_OG57_HS422_LAB
    assert(og57_select(6,0) && fmt==6 && og_fmt==6 && target_fps==4 && target_q==16);
#else
    assert(og57_select(6,0) && fmt==6 && og_fmt==6 && target_fps==4 && target_q==17);
#endif
    target_fps=2; target_q=6;
    assert(og57_select(9,0) && fmt==9 && target_fps==4 && target_q==6);
    target_fps=0; target_q=22;
    assert(og57_select(7,0) && fmt==7 && target_fps==4 && target_q==22);
    native_saved.region=region=1; target_fps=1; target_q=5;
    assert(!og57_select(6,1) && !og57_select(8,1) && !og57_select(9,0));
    proxy=0; assert(!og57_select(9,1)); proxy=1;
    assert(og57_select(9,1) && fmt==9 && target_fps==3 && target_q==5);
    target_fps=1; target_q=14;
    assert(og57_select(7,1) && fmt==7 && target_fps==3 && target_q==14);
    puts("OK: OG57 S -> HS -> S-I -> S, PAL S <-> S-I, format refusal rollback");
}
#endif
static void pick(int i,int index)
{
    rec_options[i].value=index;
    rec_options[i].on_change(rec_options+i,NULL);
}
int main(void)
{
    const PilotApi api={.memory_read=mock_read}; g_api=&api;
    unsigned profiles=0;
    for (unsigned f=6;f<=11;++f) for(unsigned pal=0;pal<=1;++pal) for(unsigned r=0;r<8;++r) {
        struct rec_state state={pal,f,r,0};
        if (!region_rate(pal,r) || !bank_item(rec_bank(&state,1),r)) continue;
        const struct bank *b=rec_bank(&state,2);
        if (b) { ++profiles; state.quality=b->row[0].value; }
        populate_record(&state,VM_STOCK);
        for (int i=0;i<3;++i) {
            assert(rec_options[i].choice_count<=8);
            for(size_t j=0;j<rec_options[i].choice_count;++j) assert(rec_names[i][j]);
        }
        assert(rec_options[0].value && rec_options[1].value);
        assert(!!rec_options[2].value==!!b);
    }
    assert(profiles==30);
    pick(3,1); assert(rec_ready && !writes && rec_options[2].value==2);
    pick(2,1); assert(writes==1 && quality==14);
    quality=18; pick(2,1); assert(writes==1 && rec_options[2].value==2);
    blocked=1; pick(2,1); assert(writes==1); blocked=0;
    reject=1; pick(2,1); assert(writes==2 && rec_options[2].value==2); reject=0;
    pick(1,1); assert(writes==3 && fps==1 && rec_options[2].value==2);
    g_mode=VM_OG4K; pick(2,1); assert(!rec_ready && writes==3);
    g_mode=VM_HDOS; fmt=8; quality=25; pick(3,1);
    assert(rec_ready && rec_options[0].choice_count==1 && rec_options[1].choice_count==1);
    pick(2,1); assert(writes==4 && quality==23);
    proxy=0; pick(2,2); assert(!rec_ready); proxy=1;
    expo=2; pick(3,1); assert(!rec_ready); expo=1;
    mode=0; pick(3,1); assert(!rec_ready); mode=1;
    corrupt=1; pick(3,1); assert(!rec_ready && writes==4);
    corrupt=0;
    for (region=0;region<2;region++) for (fps=0;fps<8;fps++) {
        quality=25;
        pick(3,1);
        unsigned mask=region ? 0x0a : 0x15;
        assert(rec_ready == !!(mask & (1u<<fps)));
        if (!rec_ready) continue;
        assert(rec_options[2].choice_count == (fps==4 ? 3u : 4u));
        assert(rec_values[2][1]==23 && rec_values[2][2]==25);
        if (fps!=4) assert(rec_values[2][3]==(fps<2 ? 28u : 29u));
    }
    assert(writes==4);
    g_mode=VM_STOCK; g_busy=1; region=1; fmt=8; fps=1; quality=25;
    assert(!native_begin(VM_OG4K) && fmt==7 && fps==3 && quality==18);
    assert(native_begin(VM_HDOS)<0);
    assert(!native_restore() && fmt==8 && fps==1 && quality==25);
    fmt=7;fps=3;quality=14;
    assert(!native_begin(VM_HDOS) && fmt==8 && fps==3);
    region=0; assert(native_restore()<0 && native_pending); region=1;
    reject=1; assert(native_restore()<0 && native_pending); reject=0;
    assert(!native_restore() && fmt==7 && fps==3 && quality==14);
    unsigned n=writes;
    assert(!native_begin(VM_OG4K) && !native_restore() && writes==n);
    /* Successful OG with no automatic conversion: preserve Sony's latest
     * compatible setting instead of replaying the S25 entry snapshot. */
    assert(!native_begin(VM_OG4K));
    native_commit_4k(&native_saved);
    fps=1; quality=8;
    mode=0; assert(native_restore()==-92 && native_pending && writes==n); mode=1;
    assert(!native_restore() && fps==1 && quality==8 && writes==n);
    assert(!native_begin(VM_OG4K) && native_saved.fps==1 && native_saved.quality==8);
    assert(!native_restore() && writes==n);
    assert(hs50_color_risk(&(struct rec_state){1,6,1,8}));
    assert(!hs50_color_risk(&(struct rec_state){1,7,1,8}));
    assert(!hs50_color_risk(&(struct rec_state){1,6,1,12}));
    fmt=7;fps=3;quality=14;
    blocked=1; assert(native_begin(VM_HDOS)<0 && writes==n); blocked=0;
    assert(!native_restore());
    proxy=0; struct rec_state preset;
    assert(rec_snapshot_proxy(&preset,0) && !rec_snapshot(&preset) && !rec_snapshot_proxy(&preset,2));
    assert(native_begin(VM_OG4K)<0 && !native_pending && writes==n);
    proxy=1;region=0;fmt=8;fps=0;quality=25;
    assert(!native_begin(VM_OG4K) && fmt==7 && fps==4 && quality==18);
    quality=16; /* user changed bitrate in the Sony menu */
    assert(!native_restore() && fmt==8 && fps==0 && quality==25);
#if PILOT_OG57_HS_LAB
    fmt=6; fps=4; quality=16; n=writes;
#if PILOT_OG57_HS422_LAB
    for(unsigned q=16;q<=24;q+=7) {
        quality=q;
        assert(!native_prepare_57() && fmt==6 && fps==4 && quality==q && writes==n);
        assert(!native_restore() && !native_pending && writes==n);
    }
    assert(!strcmp(og57_label(6,16),"HS 320M 422 10bit"));
    assert(!strcmp(og57_label(7,16),"S 320M 422 10bit"));
    assert(!strcmp(og57_label(6,23),"HS 50M 422 10bit"));
#else
    assert(!native_prepare_57() && fmt==6 && fps==4 && quality==17 && writes==n+1);
    assert(!native_restore() && !native_pending && quality==16 && writes==n+2);
#endif
    quality=27; assert(!native_prepare_57() && quality==24 && !native_restore() && quality==27);
    reject=1; assert(native_prepare_57()==-91 && !native_pending && quality==27); reject=0;
    fmt=9; quality=6; n=writes;
    assert(!native_prepare_57() && fmt==9 && fps==4 && quality==6 && writes==n && !native_restore());
    region=1; fps=3; quality=5;
    assert(!native_prepare_57() && fmt==9 && fps==3 && quality==5 && writes==n && !native_restore());
    region=0; fps=4;
    proxy=0; assert(native_prepare_57()==-92 && !native_pending && writes==n); proxy=1;
    fmt=7; quality=18;
    assert(!native_prepare_57() && fmt==7 && fps==4 && writes==n && !native_restore());
    region=1; fps=3;
    assert(!native_prepare_57() && fmt==7 && fps==3 && writes==n && !native_restore());
    test_og57_switch();
    puts("OK: 5.7K HS24 420 clamp + restore, proxy refusal, S and S-I 24/25");
#endif
    n=writes; mode=0; assert(native_begin(VM_HDOS)<0 && !native_pending && writes==n);
    mode=1; corrupt=1; assert(native_begin(VM_OG4K)<0 && !native_pending && writes==n);
    puts("OK: Sony profile PAL/NTSC auto-selection, busy owner, restore/retry and context guards");
    puts("OK: 30 quality profiles, stale picker, stock fps, guard failures, OG exclusion and HD OS quality");
}
