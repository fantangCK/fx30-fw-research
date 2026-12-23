/* FX30 6.01: stock record-quality descriptors, keyed by the live shooting profile.
 * This changes only the original recording-quality model; it never enables OG/OS.
 * Descriptor tuples audited against stock appFw SHA-256 72d9136f...b24883. */
#include "../features.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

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
    ROW(1,12,0x1e2e9b8,"150M 4:2:0 10bit"),ROW(3,21,0x1e2e948,"75M 4:2:0 10bit"),
    ROW(4,26,0x1e2e910,"45M 4:2:0 10bit")}};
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
    {OG,HS4K,PAL,RATE50,&hs50og,"OG HS 4K 50p Quality"},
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
        readptr(p+0x78) != b+t->get || readptr(p+0x80) != b+t->set ||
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
    return p && i<p->table->count ? p->table->options[i].label : "";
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
    const struct profile *p=profile(id);
    if (!p || i>=p->table->count || id!=ramfx_quality_current(b)) return "Reopen Quality for this mode";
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

