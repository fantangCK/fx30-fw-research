/* FX30 6.01: stock record-quality descriptors, keyed by the live shooting profile.
 * This changes only the original recording-quality model; it never enables OG/OS.
 * Descriptor tuples audited against stock appFw SHA-256 72d9136f...b24883. */
#include "../features.h"
#if RAMFX_OG4_HS422_LAB
#include "../camera/og-menu/og4-hs50.h"
#endif
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#include <fcntl.h>

#if defined(__GLIBC__) && defined(__aarch64__)
__asm__(".symver pthread_mutex_lock,pthread_mutex_lock@GLIBC_2.17");
__asm__(".symver pthread_mutex_unlock,pthread_mutex_unlock@GLIBC_2.17");
#endif

int ramfx_hs200m_sync(void);
int ramfx_hs200m_current(void);
const char *ramfx_hs200m_select(int mode);
static int hs200m_probe(void);

enum { STOCK, OG, HD_OS, HS_AP };
enum { HS4K = 6, S4K = 7, SHD = 8, SI4K = 9, SIHD = 10, DCI = 11 };
enum { NTSC, PAL };
enum { RATE60, RATE50, RATE30, RATE25, RATE24, RATE_DCI24 = 7 };
typedef uint32_t (*get_fn)(void);
typedef void (*set_fn)(uint32_t);
typedef const uint32_t *(*cell_fn)(void);
struct row { unsigned slot, value, inhibit; const char *label; };
struct table {
    unsigned pid, parent, rows, display, get, set, inhibit;
    unsigned count;
    struct row options[5];
};
#define ROW(i,v,f,s) {i,v,f,s}
static const struct table s24 = {0x3a9,0x43e9cb8,0x43eb888,0x1de53e0,0x1de7894,0x1e4a464,0x1e2e328,3,{
    ROW(2,22,0x1e2e398,"60M 4:2:0 8bit"),ROW(1,18,0x1e2e3d0,"100M 4:2:0 8bit"),ROW(0,16,0x1e2e408,"100M 4:2:2 10bit")}};
static const struct table s25 = {0x3a8,0x43f34a0,0x43f4f50,0x1de52e0,0x1de781c,0x1e4a4e0,0x1e2e440,3,{
    ROW(2,22,0x1e2e4b0,"60M 4:2:0 8bit"),ROW(1,18,0x1e2e4e8,"100M 4:2:0 8bit"),ROW(0,14,0x1e2e520,"140M 4:2:2 10bit")}};
static const struct table s50 = {0x3a7,0x43f3540,0x43f51b0,0x1de51d4,0x1de77a4,0x1e4a55c,0x1e2e558,2,{
    ROW(0,8,0x1e2e600,"200M 4:2:2 10bit"),ROW(1,13,0x1e2e5c8,"150M 4:2:0 8bit")}};
static const struct table hs24 = {0x3a5,0x43ece98,0x43edb40,0x1de4fe4,0x1de76b4,0x1e4a654,0x1e2e718,5,{
    ROW(0,16,0x1e2e868,"100M 4:2:2 10bit"),ROW(1,17,0x1e2e830,"100M 4:2:0 10bit"),
    ROW(2,23,0x1e2e7f8,"50M 4:2:2 10bit"),ROW(3,24,0x1e2e7c0,"50M 4:2:0 10bit"),ROW(4,27,0x1e2e788,"30M 4:2:0 10bit")}};
static const struct table hs50 = {0x3a4,0x43f6b30,0x43f7468,0x1de4ed8,0x1de763c,0x1e4a6d0,0x1e2e8a0,5,{
    ROW(0,8,0x1e2e9f0,"200M 4:2:2 10bit"),ROW(1,12,0x1e2e9b8,"150M 4:2:0 10bit"),
    ROW(2,16,0x1e2e980,"100M 4:2:2 10bit"),ROW(3,21,0x1e2e948,"75M 4:2:0 10bit"),ROW(4,26,0x1e2e910,"45M 4:2:0 10bit")}};
static const struct table hs50og = {0x3a4,0x43f6b30,0x43f7468,0x1de4ed8,0x1de763c,0x1e4a6d0,0x1e2e8a0,3,{
    ROW(1,12,0x1e2e9b8,"150M 4:2:0 10bit"),
    ROW(3,21,0x1e2e948,"75M 4:2:0 10bit"),ROW(4,26,0x1e2e910,"45M 4:2:0 10bit")}};
static const struct table hd50 = {0x3ab,0x43f3680,0x43f55d8,0x1de55d0,0x1de7984,0x1e4a36c,0x1e2e130,3,{
    ROW(0,23,0x1e2e210,"50M 4:2:2 10bit"),ROW(1,25,0x1e2e1d8,"50M 4:2:0 8bit"),ROW(2,28,0x1e2e1a0,"25M 4:2:0 8bit")}};
static const struct table si24 = {0x3b3,0x43ee858,0x43efb78,0x1de5d98,0x1de7d44,0x1e49f8c,0x1e2db10,1,{
    ROW(0,6,0x1e2db80,"240M 4:2:2 10bit")}};
static const struct table si25 = {0x3b2,0x43ee8f8,0x43efca8,0x1de5ca8,0x1de7ccc,0x1e4a008,0x1e2dbb8,1,{
    ROW(0,5,0x1e2dc28,"250M 4:2:2 10bit")}};
static const struct table si50 = {0x3b0,0x43eea38,0x43eff08,0x1de5ac8,0x1de7bdc,0x1e4a100,0x1e2dd08,1,{
    ROW(0,1,0x1e2dd78,"500M 4:2:2 10bit")}};
static const struct table hd25 = {0x3ac,0x43f35e0,0x43f5378,0x1de56dc,0x1de79fc,0x1e4a2f0,0x1e2e018,3,{ROW(0,23,0x1e2e0f8,"50M 4:2:2 10bit"),ROW(1,25,0x1e2e0c0,"50M 4:2:0 8bit"),ROW(2,29,0x1e2e088,"16M 4:2:0 8bit")}};
static const struct table hd24 = {0x3ad,0x43e9d58,0x43ebae8,0x1de57dc,0x1de7a74,0x1e4a274,0x1e2df38,2,{ROW(0,23,0x1e2dfe0,"50M 4:2:2 10bit"),ROW(1,25,0x1e2dfa8,"50M 4:2:0 8bit")}};
static const struct table si60 = {0x3af,0x43eead8,0x43f0038,0x1de59cc,0x1de7b64,0x1e4a17c,0x1e2ddb0,1,{ROW(0,0,0x1e2de20,"600M 4:2:2 10bit")}};
static const struct table si30 = {0x3b1,0x43ee998,0x43efdd8,0x1de5bb8,0x1de7c54,0x1e4a084,0x1e2dc60,1,{ROW(0,3,0x1e2dcd0,"300M 4:2:2 10bit")}};
static const struct table sihd60 = {0x3b4,0x43eedf8,0x43f0628,0x1de5e88,0x1de7dbc,0x1e49f10,0x1e2da68,1,{ROW(0,7,0x1e2dad8,"222M 4:2:2 10bit")}};
static const struct table sihd50 = {0x3b5,0x43eed58,0x43f04f8,0x1de5f84,0x1de7e34,0x1e49e94,0x1e2d9c0,1,{ROW(0,11,0x1e2da30,"185M 4:2:2 10bit")}};
static const struct table sihd30 = {0x3b6,0x43eecb8,0x43f03c8,0x1de6074,0x1de7eac,0x1e49e18,0x1e2d918,1,{ROW(0,15,0x1e2d988,"111M 4:2:2 10bit")}};
static const struct table sihd25 = {0x3b7,0x43eec18,0x43f0298,0x1de6164,0x1de7f24,0x1e49d9c,0x1e2d870,1,{ROW(0,19,0x1e2d8e0,"93M 4:2:2 10bit")}};
static const struct table sihd24 = {0x3b8,0x43eeb78,0x43f0168,0x1de6254,0x1de7f9c,0x1e49d20,0x1e2d7c8,1,{ROW(0,20,0x1e2d838,"89M 4:2:2 10bit")}};
static const struct table dci60 = {0x3b9,0x43f84d0,0x43fa238,0x1de6344,0x1de8014,0x1e49ca4,0x1e2d720,1,{ROW(0,0,0x1e2d790,"600M 4:2:2 10bit")}};
static const struct table dci50 = {0x3ba,0x43f8430,0x43fa108,0x1de6440,0x1de808c,0x1e49c28,0x1e2d678,1,{ROW(0,1,0x1e2d6e8,"500M 4:2:2 10bit")}};
static const struct table dci30 = {0x3bb,0x43f8390,0x43f9fd8,0x1de6530,0x1de8104,0x1e49bac,0x1e2d5d0,1,{ROW(0,3,0x1e2d640,"300M 4:2:2 10bit")}};
static const struct table dci25 = {0x3bc,0x43f82f0,0x43f9ea8,0x1de6620,0x1de817c,0x1e49b30,0x1e2d528,1,{ROW(0,5,0x1e2d598,"250M 4:2:2 10bit")}};
static const struct table dci2398 = {0x3bd,0x43f8250,0x43f9d78,0x1de6710,0x1de81f4,0x1e49ab4,0x1e2d480,1,{ROW(0,6,0x1e2d4f0,"240M 4:2:2 10bit")}};
static const struct table dci24 = {0x3be,0x43ff4d0,0x4400338,0x1de6800,0x1de826c,0x1e49a38,0x1e2d3d8,1,{ROW(0,6,0x1e2d448,"240M 4:2:2 10bit")}};
#undef ROW
static const struct profile {
    unsigned mode, format, region, rate;
    const struct table *table;
    const char *label;
} profiles[] = {
    {STOCK,S4K,NTSC,RATE24,&s24,"S 4K 23.98p Quality"},
    {STOCK,S4K,PAL,RATE25,&s25,"S 4K 25p Quality"},
    {STOCK,S4K,NTSC,RATE30,&s25,"S 4K 29.97p Quality"},
    {STOCK,S4K,NTSC,RATE60,&s50,"S 4K 59.94p Quality"},
    {STOCK,S4K,PAL,RATE50,&s50,"S 4K 50p Quality"},
    {STOCK,HS4K,NTSC,RATE24,&hs24,"HS 4K 23.98p Quality"},
    {STOCK,HS4K,NTSC,RATE60,&hs50,"HS 4K 59.94p Quality"},
    {STOCK,HS4K,PAL,RATE50,&hs50,"HS 4K 50p Quality"},
    {STOCK,SHD,NTSC,RATE60,&hd50,"S HD 59.94p Quality"},
    {STOCK,SHD,PAL,RATE50,&hd50,"S HD 50p Quality"},
    {STOCK,SI4K,NTSC,RATE24,&si24,"S-I 4K 23.98p Quality"},
    {STOCK,SI4K,PAL,RATE25,&si25,"S-I 4K 25p Quality"},
    {STOCK,SI4K,PAL,RATE50,&si50,"S-I 4K 50p Quality"},
    {STOCK,SHD,NTSC,RATE24,&hd24,"S HD 23.98p Quality"},
    {STOCK,SHD,NTSC,RATE30,&hd25,"S HD 29.97p Quality"},
    {STOCK,SHD,PAL,RATE25,&hd25,"S HD 25p Quality"},
    {STOCK,SI4K,NTSC,RATE30,&si30,"S-I 4K 29.97p Quality"},
    {STOCK,SI4K,NTSC,RATE60,&si60,"S-I 4K 59.94p Quality"},
    {STOCK,SIHD,NTSC,RATE24,&sihd24,"S-I HD 23.98p Quality"},
    {STOCK,SIHD,NTSC,RATE30,&sihd30,"S-I HD 29.97p Quality"},
    {STOCK,SIHD,NTSC,RATE60,&sihd60,"S-I HD 59.94p Quality"},
    {STOCK,SIHD,PAL,RATE25,&sihd25,"S-I HD 25p Quality"},
    {STOCK,SIHD,PAL,RATE50,&sihd50,"S-I HD 50p Quality"},
    {STOCK,DCI,NTSC,RATE24,&dci2398,"S-I DCI 23.98p Quality"},
    {STOCK,DCI,NTSC,RATE30,&dci30,"S-I DCI 29.97p Quality"},
    {STOCK,DCI,NTSC,RATE60,&dci60,"S-I DCI 59.94p Quality"},
    {STOCK,DCI,PAL,RATE25,&dci25,"S-I DCI 25p Quality"},
    {STOCK,DCI,PAL,RATE50,&dci50,"S-I DCI 50p Quality"},
    {STOCK,DCI,NTSC,RATE_DCI24,&dci24,"S-I DCI 24.00p Quality"},
    {STOCK,DCI,PAL,RATE_DCI24,&dci24,"S-I DCI 24.00p Quality"},
    {OG,S4K,NTSC,RATE24,&s24,"OG S 4K 23.98p Quality"},
    {OG,S4K,PAL,RATE25,&s25,"OG S 4K 25p Quality"},
    {OG,S4K,PAL,RATE50,&s50,"OG S 4K 50p Quality"},
#if RAMFX_OG4_HS422_LAB
    {OG,HS4K,PAL,RATE50,&hs50,"OG HS 4K 50p Quality"},
#else
    {OG,HS4K,PAL,RATE50,&hs50og,"OG HS 4K 50p Quality"},
#endif
    {HS_AP,HS4K,NTSC,RATE24,&hs24,"HS 4K 23.98p AP Quality"},
    {HD_OS,SHD,NTSC,RATE60,&hd50,"HD OS 59.94p Quality"},
    {HD_OS,SHD,PAL,RATE50,&hd50,"HD OS 50p Quality"},
    {OG,S4K,NTSC,RATE30,&s25,"OG S 4K 29.97p Quality"},
    {HD_OS,SHD,NTSC,RATE24,&hd24,"HD OS 23.98p Quality"},
    {HD_OS,SHD,NTSC,RATE30,&hd25,"HD OS 29.97p Quality"},
    {HD_OS,SHD,PAL,RATE25,&hd25,"HD OS 25p Quality"}
};

static const struct profile *profile(unsigned id)
{
    return id && id <= sizeof(profiles)/sizeof(*profiles) ? &profiles[id - 1] : NULL;
}

unsigned ramfx_quality_match(int og, int os, unsigned format, unsigned region, unsigned rate)
{
    if (og < 0 || og > RAMFX_OG_57K || os < 0 || (os && og)) return 0;
    if (og == RAMFX_OG_57K && rate <= RATE50) return 0;
    unsigned mode = og == RAMFX_OG_HS_AP ? HS_AP : og ? OG : os ? HD_OS : STOCK;
    for (unsigned i = 0; i < sizeof(profiles)/sizeof(*profiles); ++i) {
        const struct profile *p = profiles + i;
        if (p->mode == mode && p->format == format && p->region == region && p->rate == rate)
            return i + 1;
    }
    return 0;
}

static uint32_t read32(uintptr_t a) { uint32_t v; memcpy(&v,(const void *)a,sizeof(v)); return v; }
static uintptr_t readptr(uintptr_t a) { uintptr_t v; memcpy(&v,(const void *)a,sizeof(v)); return v; }

static int anchors_match(uintptr_t b, const struct table *t)
{
    uintptr_t p=b+t->parent, r=b+t->rows;
    if (read32(p+0x54) != t->count+1 || readptr(p+0x58) != r ||
        read32(p+0x64) != t->pid || readptr(p+0x70) != b+t->display ||
        readptr(p+0x78) != b+t->get ||
#if RAMFX_OG4_HS422_LAB
        (readptr(p+0x80) != b+t->set && (t!=&hs50 ||
         !ramfx_og4_guard_matches(b,t->parent,b+t->set,readptr(p+0x80)))) ||
#else
        readptr(p+0x80) != b+t->set ||
#endif
        readptr(p+0xa8) != b+t->inhibit)
        return 0;
    for (unsigned i=0;i<t->count;i++) {
        const struct row *v=t->options+i;
        uintptr_t a=r+v->slot*0x98;
        if (read32(a+0x40) != v->value || read32(a+0x44)!=t->pid ||
            readptr(a+0x78)!=b+v->inhibit ||
            !*(const unsigned char *)(a+0x22)) return 0;
    }
    return 1;
}

#if RAMFX_OG4_HS422_LAB
int ramfx_og50_sample(uintptr_t b, struct og50_sample *out)
{
    if (!ramfx_record_read(b,&out->rec)) return 0;
    if (out->rec.format!=HS4K || out->rec.rate!=RATE50) return 1;
    const uintptr_t p=b+0x43e6078;
    uintptr_t set=readptr(p+0x80);
    if (read32(p+0x64)!=0x3f3 || readptr(p+0x78)!=b+0x1de976c ||
        readptr(p+0xa8)!=b+0x1e29bdc || (set!=b+0x1e3505c &&
        !ramfx_og4_guard_matches(b,0x43e6078,b+0x1e3505c,set)) || !anchors_match(b,&hs50)) return 0;
    const volatile uint32_t *proxy=((cell_fn)(b+0x2935738))();
    if (!proxy) return 0;
    out->proxy_cell=*proxy;
    out->proxy=((get_fn)(b+0x1de976c))();
    out->quality=((get_fn)(b+hs50.get))();
    return 1;
}

/* Native quality picker and RAMFX Bitrate share the same verified setter.
 * Never re-enter the installed parent hook or overwrite a third-party value. */
static unsigned char changing, uncertain;
int ramfx_og50_fault(void){return __atomic_load_n(&uncertain,__ATOMIC_ACQUIRE);}
void ramfx_og50_clear_fault(void){__atomic_store_n(&uncertain,0,__ATOMIC_RELEASE);}
static int change_hs50(uintptr_t b, unsigned target)
{
    if (!b || !og50_quality_ok(target) || !ramfx_og50_ready() ||
        !ramfx_og50_guard_intact(b) || !ramfx_og50_live()) return 0;
    const volatile uint32_t *mode=((cell_fn)(b+0x293c9e4))();
    const volatile uint32_t *expo=((cell_fn)(b+0x294e2c0))();
    if (!mode || *mode!=1 || !expo || *expo==2 || *expo==~0u) return 0;
    get_fn get=(get_fn)(b+hs50.get);
    unsigned before=get();
    if (!og50_quality_ok(before)) return 0;
    if (before==target) return 1;
    const struct row *next=NULL, *old=NULL;
    for (unsigned i=0;i<hs50.count;i++) {
        if (hs50.options[i].value==target) next=hs50.options+i;
        if (hs50.options[i].value==before) old=hs50.options+i;
    }
    if (!next || !old || ((get_fn)(b+hs50.inhibit))() || ((get_fn)(b+next->inhibit))() ||
        *mode!=1 || *expo==2 || *expo==~0u || !ramfx_og50_ready() ||
        !ramfx_og50_live() || get()!=before) return 0;
    set_fn set=(set_fn)(b+hs50.set);
    set(target);
    unsigned after=get();
    if (after==before && ramfx_og50_live() && get()==before) return 0;
    if (after==target && *mode==1 && *expo!=2 && *expo!=~0u &&
        ramfx_og50_ready() && ramfx_og50_live() && get()==target) return 1;
    /* Only undo a still-owned target on a stable, permitted route. */
    if (after==target && *mode==1 && *expo!=2 && *expo!=~0u && ramfx_og50_ready() && ramfx_og50_live() &&
        !((get_fn)(b+hs50.inhibit))() && !((get_fn)(b+old->inhibit))() && get()==target) {
        set(before);
        if (get()==before && ramfx_og50_live()) return 0;
    }
    __atomic_store_n(&uncertain,1,__ATOMIC_RELEASE);
    fprintf(stderr,"FX30_RAMFX_OG50 check native settings; recovery required\n");
    return 0;
}
int ramfx_og50_change(uintptr_t b,unsigned target)
{
    if (__atomic_test_and_set(&changing,__ATOMIC_ACQUIRE)) return 0;
    int ok=change_hs50(b,target);
    __atomic_clear(&changing,__ATOMIC_RELEASE);
    return ok;
}
#endif

unsigned ramfx_quality_current(uintptr_t b)
{
    if (!b) return 0;
    const uint32_t *mode=((cell_fn)(b+0x293c9e4))();
    const uint32_t *expo=((cell_fn)(b+0x294e2c0))();
    if (!mode || !expo || *mode!=1 || *expo==2) return 0;
    const int og=ramfx_og_mode(), os=ramfx_os_state();
    if (og<0 || os<0 || (os && og)) return 0;
    const unsigned fmt=((get_fn)(b+0x1de69f4))();
    unsigned rate_get;
    switch (fmt) {
    case HS4K: rate_get=0x1de727c; break;
    case S4K: rate_get=0x1de72f4; break;
    case SHD: rate_get=0x1de736c; break;
    case SI4K: rate_get=0x1de73e4; break;
    case SIHD: rate_get=0x1de745c; break;
    case DCI: rate_get=0x1de74d4; break;
    default: return 0;
    }
    const uint32_t *region=((cell_fn)(b+0x293dc78))();
    if (!region) return 0;
    unsigned id=ramfx_quality_match(og,os,fmt,*region,((get_fn)(b+rate_get))());
    const struct profile *p=profile(id);
    if (!p) return 0;
    /* Existing OG overwrites the same native setter slot. Delegate OG writes
       to its existing state-lock/backend, never reinterpret the hook slot. */
#if RAMFX_OG4_HS422_LAB
    if (p->mode==OG && p->table==&hs50 && !ramfx_og50_live()) return 0;
#endif
    if (p->mode==OG) return id;
    if (p->mode==HS_AP && ((get_fn)(b+0x1de976c))()!=1) return 0;
    return anchors_match(b,p->table) && ((get_fn)(b+p->table->display))() ? id : 0;
}

const char *ramfx_quality_title(unsigned id)
{
    const struct profile *p=profile(id);
    return p ? p->label : "Quality";
}

unsigned ramfx_quality_count(unsigned id)
{
    const struct profile *p=profile(id);
    return p ? p->table->count : 0;
}

const char *ramfx_quality_label(unsigned id,unsigned i)
{
    const struct profile *p=profile(id);
    if (!p || i>=p->table->count) return "";
    /* The 45M rung is retuned to 200M in the encoder rate-control block by
     * the hs200m patch; the label reports the live state so the menu never
     * claims the stock bitrate when the retune is in place or missing. */
    if (p->table->options[i].value==26 &&
        (p->table==&hs50 || p->table==&hs50og))
        return hs200m_probe() ? "200M 4:2:0 10bit" : "45M 4:2:0 10bit";
    return p->table->options[i].label;
}

int ramfx_quality_selected(uintptr_t b,unsigned id,unsigned i)
{
    const struct profile *p=profile(id);
    if (!p || i>=p->table->count || id!=ramfx_quality_current(b)) return 0;
    return p->mode==OG ? ramfx_og_quality((int)i,0) :
        ((get_fn)(b+p->table->get))()==p->table->options[i].value;
}

const char *ramfx_quality_apply(uintptr_t b,unsigned id,unsigned i)
{
#if RAMFX_OG4_HS422_LAB
    if (ramfx_og50_fault()) return "Restart Required";
    if (!ramfx_og50_ordered())
#endif
        ramfx_hs200m_sync();
    const struct profile *p=profile(id);
    if (!p || i>=p->table->count || id!=ramfx_quality_current(b)) return "Reopen Quality for this mode";
#if RAMFX_OG4_HS422_LAB
    if (p->mode==OG && p->table==&hs50) {
        if (ramfx_og_quality((int)i,1)) return NULL;
        return ramfx_og50_fault() ? "Restart Required" : "OG quality rejected";
    }
#endif
    if (p->mode==OG) return ramfx_og_quality((int)i,1) ? NULL : "OG quality rejected";
    const struct table *t=p->table;
    const struct row *row=t->options+i;
    get_fn get=(get_fn)(b+t->get);
    set_fn set=(set_fn)(b+t->set);
    if (((get_fn)(b+t->inhibit))() || ((get_fn)(b+row->inhibit))()) return "Unavailable in stock rules";
    unsigned before=get();
    if (before==row->value) return NULL;
    set(row->value);
    unsigned after=get();
    fprintf(stderr,"FX30_RAMFX_QUALITY pid=%#x profile=%u before=%u requested=%u after=%u\n",
            t->pid,id,before,row->value,after);
    if (ramfx_quality_current(b)!=id) return "Mode changed; check native setting";
    if (after==row->value) return NULL;
    if (after!=before) {
        for (unsigned j=0;j<t->count;j++) {
            const struct row *old=t->options+j;
            if (old->value==before && !((get_fn)(b+t->inhibit))() &&
                !((get_fn)(b+old->inhibit))()) {
                set(before);
                if (get()==before) return "Rejected; original restored";
                break;
            }
        }
        return "Quality readback; check native";
    }
    return "Quality rejected";
}

/* Default XAVC HS 4K OG is 4:2:0 only (except the scoped PAL HS50 lab): the 4:2:2 rungs share
 * the nominal bitrate but reboot the encoder at the 2560 open-gate height.
 * Native HS 23.98p has a 4:2:0 sibling at 100M/50M.  At 50p the 4:2:2 rungs
 * fall to the next lower 4:2:0 rung (200M -> 150M, 100M -> 75M). */
struct hs_rung { unsigned value, target; };
static const struct hs_rung hs24_420[] = {
    {16,17},{17,17},{23,24},{24,24},{27,27}
};
#if !RAMFX_OG4_HS422_LAB
static const struct hs_rung hs50_420[] = {
    {8,12},{12,12},{16,21},{21,21},{26,26}
};
#endif

const char *ramfx_hs_quality_420(uintptr_t b)
{
    if (!b) return "OG: HS quality read";
    if (((get_fn)(b+0x1de69f4))()!=HS4K) return NULL;
    const struct table *t;
    const struct hs_rung *map;
    unsigned n, rate;
    switch (rate=((get_fn)(b+0x1de727c))()) {
    case RATE24: t=&hs24; map=hs24_420; n=sizeof hs24_420/sizeof *hs24_420; break;
    case RATE50:
#if RAMFX_OG4_HS422_LAB
        return "OG: Check HS50/Proxy"; /* rate changed after route selection */
#else
        t=&hs50; map=hs50_420; n=sizeof hs50_420/sizeof *hs50_420; break;
#endif
    default: return NULL;   /* not a native HS 4K rate; the frame-rate gate reports it */
    }
    if (!anchors_match(b,t)) return "OG: HS quality guard";
    get_fn get=(get_fn)(b+t->get);
    const unsigned before=get();
    unsigned target=0;
    for (unsigned i=0;i<n;i++) if (map[i].value==before) target=map[i].target;
    if (!target) return "OG: HS select bitrate";
    if (target==before) return NULL;
    const struct row *row=NULL;
    for (unsigned i=0;i<t->count;i++) if (t->options[i].value==target) row=t->options+i;
    if (!row || ((get_fn)(b+t->inhibit))() || ((get_fn)(b+row->inhibit))())
        return "OG: HS 420 locked";
    ((set_fn)(b+t->set))(target);
    const unsigned after=get();
    fprintf(stderr,"FX30_RAMFX_HS_420 rate=%u before=%u target=%u after=%u\n",
            rate,before,target,after);
    if (after==target) return NULL;
    ((set_fn)(b+t->set))(before);
    return "OG: HS 420 rejected";
}

/* ---- HS 200M 4:2:0 rate-control retune (45M rung -> 200M) ---- */
#define HS200M_AVBASE 0x401000000UL
#define HS200M_WINOFF 0x390000
#define HS200M_WINLEN 0x3f000

/* class 35 = the 45M 4:2:0 10-bit rungs of HS 4K 50p/59.94p, sacrificed for a
 * 200M 4:2:0 mode.  The donor tuple is the native 200M 4:2:2 class-21
 * rate-control block at +0xac (target/max/CPB as scale+value pairs):
 * identical in all four class-21 profiles and level-neutral (+0x9e is 0x99
 * on both sides), so only these 24 bytes move per profile.  The tier stays
 * a coherent native 4:2:0 configuration end to end — menu value, pipeline
 * chroma and encoder all agree — which is exactly what the in-place chroma
 * conversion could not provide. */
static const struct { uint32_t key, prof; } hs200m_targets[] = {
    { 102106, 0x3c84e8 }, { 101818, 0x3c86e8 }, { 101820, 0x3c88e8 },
    { 102107, 0x3c85e8 }, { 101819, 0x3c87e8 }, { 101821, 0x3c89e8 },
};
static const uint8_t hs200m_donor[24] = {
    0x08,0x00,0x00,0x00, 0xae,0x2f,0x00,0x00, 0x08,0x00,0x00,0x00,
    0xa2,0x30,0x00,0x00, 0x06,0x00,0x00,0x00, 0x31,0x0a,0x03,0x00
};
static const uint8_t hs200m_stock[24] = {
    0x00,0x00,0x00,0x00, 0x94,0xba,0x0a,0x00, 0x06,0x00,0x00,0x00,
    0xc5,0x2d,0x00,0x00, 0x04,0x00,0x00,0x00, 0x6b,0xdc,0x02,0x00
};

static uint32_t rd32(volatile uint8_t *p)
{
    uint32_t v;
    memcpy(&v, (const void *)p, 4);
    return v;
}

/* Runtime switch state: 1 = the 45M rung carries the 200M donor rate-control
 * block, 0 = the rung is stock 45M.  RAM-only, so every import starts in the
 * retuned state; the RAMFX menu flips it live. */
static int hs200m_mode = 1;

/* Symmetric guarded rewrite of all six class-35 rate-control blocks from
 * `from` to `to` (either direction).  Idempotent; any key or byte mismatch
 * skips that profile, so a foreign memory layout is never written. */
static int hs200m_rewrite(const uint8_t *from, const uint8_t *to, const char *tag)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) {
        fprintf(stderr, "FX30_RAMFX_HS200M no /dev/mem\n");
        return 0;
    }
    volatile uint8_t *av = mmap(NULL, HS200M_WINLEN, PROT_READ | PROT_WRITE,
                                MAP_SHARED, fd, HS200M_AVBASE + HS200M_WINOFF);
    if (av == MAP_FAILED) {
        fprintf(stderr, "FX30_RAMFX_HS200M mmap failed\n");
        close(fd);
        return 0;
    }
    int patched = 0, already = 0, skipped = 0;
    for (unsigned i = 0; i < sizeof(hs200m_targets) / sizeof(hs200m_targets[0]); i++) {
        volatile uint8_t *p = av + (hs200m_targets[i].prof - HS200M_WINOFF);
        if (rd32(p + 0x20) != hs200m_targets[i].key) {
            fprintf(stderr, "FX30_RAMFX_HS200M key mismatch for %u\n", hs200m_targets[i].key);
            skipped++;
            continue;
        }
        volatile uint8_t *rc = p + 0xac;
        if (memcmp((const void *)rc, to, 24) == 0) {
            already++;
            continue;
        }
        if (memcmp((const void *)rc, from, 24) != 0) {
            fprintf(stderr, "FX30_RAMFX_HS200M %s source bytes mismatch for %u\n", tag, hs200m_targets[i].key);
            skipped++;
            continue;
        }
        memcpy((void *)rc, to, 24);
        if (memcmp((const void *)rc, to, 24) == 0)
            patched++;
        else
            skipped++;
    }
    munmap((void *)av, HS200M_WINLEN);
    close(fd);
    if (patched || skipped)
        fprintf(stderr, "FX30_RAMFX_HS200M %s patched=%d already=%d skipped=%d\n", tag, patched, already, skipped);
    return skipped == 0;
}

static pthread_mutex_t hs200m_lock = PTHREAD_MUTEX_INITIALIZER;

static int hs200m_sync_unlocked(void)
{
    return hs200m_mode ? hs200m_rewrite(hs200m_stock, hs200m_donor, "retune")
                       : hs200m_rewrite(hs200m_donor, hs200m_stock, "restore");
}

/* Re-assert the currently selected mode; every hook site calls this so a
 * user switch to stock 45M is never overridden by a later re-application.
 * The watchdog, constructor, quality action and OG activation can otherwise
 * race while rewriting the same six profile blocks. */
int ramfx_hs200m_sync(void)
{
    pthread_mutex_lock(&hs200m_lock);
    int rc = hs200m_sync_unlocked();
    pthread_mutex_unlock(&hs200m_lock);
    return rc;
}

int ramfx_hs200m_current(void)
{
    pthread_mutex_lock(&hs200m_lock);
    int mode = hs200m_mode;
    pthread_mutex_unlock(&hs200m_lock);
    return mode;
}

/* RAMFX menu switch: mode 1 retunes the 45M rung to 200M, mode 0 restores
 * the stock 45M rate control.  Returns NULL when the full rewrite landed. */
const char *ramfx_hs200m_select(int mode)
{
    pthread_mutex_lock(&hs200m_lock);
    hs200m_mode = mode ? 1 : 0;
    int rc = hs200m_sync_unlocked();
    pthread_mutex_unlock(&hs200m_lock);
    return rc ? NULL : "HS200M rewrite incomplete";
}

/* Read-only retune state probe: 1 when all six class-35 profiles carry the
 * donor rate-control block, 0 otherwise.  Drives the Quality menu label. */
static int hs200m_probe(void)
{
    pthread_mutex_lock(&hs200m_lock);
    int fd = open("/dev/mem", O_RDONLY);
    if (fd < 0) {
        pthread_mutex_unlock(&hs200m_lock);
        return 0;
    }
    volatile uint8_t *av = mmap(NULL, HS200M_WINLEN, PROT_READ,
                                MAP_SHARED, fd, HS200M_AVBASE + HS200M_WINOFF);
    if (av == MAP_FAILED) {
        close(fd);
        pthread_mutex_unlock(&hs200m_lock);
        return 0;
    }
    int ok = 1;
    for (unsigned i = 0; i < sizeof(hs200m_targets) / sizeof(hs200m_targets[0]); i++) {
        volatile uint8_t *p = av + (hs200m_targets[i].prof - HS200M_WINOFF);
        if (rd32(p + 0x20) != hs200m_targets[i].key ||
            memcmp((const void *)(p + 0xac), hs200m_donor, 24) != 0) {
            ok = 0;
            break;
        }
    }
    munmap((void *)av, HS200M_WINLEN);
    close(fd);
    pthread_mutex_unlock(&hs200m_lock);
    return ok;
}

__attribute__((constructor)) static void hs200m_constructor(void)
{
    ramfx_hs200m_sync();
}
