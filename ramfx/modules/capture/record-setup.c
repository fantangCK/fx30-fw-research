/* FX30 6.01: stock recording-model selection; never changes TV System or OG/OS. */
#include "../features.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

enum { FMT_HS=6,FMT_S=7,FMT_HD=8,FMT_SI=9,FMT_SI_HD=10,FMT_DCI=11 };
enum { RES_FHD, RES_UHD, RES_DCI };
struct row { unsigned va,value,show,block; };
struct native { unsigned parent,pid,get,set,block,count; struct row options[7]; };
#define R(a,b,c,d) {a,b,c,d}
static const struct native format = {0x43afa88,0x399,0x1de69f4,0x1e34a58,0x1e2f748,6,{
    R(0x4366748,6,0x1e34708,0x1e2f8d0),R(0x43667e0,7,0x1e34708,0x1e2f898),
    R(0x4366878,8,0x1e34708,0x1e2f860),R(0x4366910,9,0x1e34708,0x1e2f828),
    R(0x43669a8,10,0x1e34708,0x1e2f7f0),R(0x4366a40,11,0x1e34708,0x1e2f7b8)}};
static const struct native rates[] = {
 {0x43dd5a8,0x39c,0x1de727c,0x1e498ec,0x1e2f4a8,5,{
    R(0x43df420,0,0x1e33b88,0x1e2f5f8),R(0x43df4b8,1,0x1e3395c,0x1e2f5c0),
    R(0x43df550,4,0x1e33b84,0x1e2f588),R(0x43df5e8,5,0x1e33b80,0x1e2f550),R(0x43df680,6,0x1e33958,0x1e2f518)}},
 {0x43d7398,0x39d,0x1de72f4,0x1e49870,0x1e2f2b0,7,{
    R(0x43db120,0,0x1e33b7c,0x1e2f470),R(0x43db1b8,1,0x1e33954,0x1e2f438),
    R(0x43db250,2,0x1e33b78,0x1e2f400),R(0x43db2e8,3,0x1e33950,0x1e2f3c8),
    R(0x43db380,4,0x1e33b74,0x1e2f390),R(0x43db418,5,0x1e33b70,0x1e2f358),R(0x43db4b0,6,0x1e3394c,0x1e2f320)}},
 {0x43d7438,0x39e,0x1de736c,0x1e497f4,0x1e2f0b8,7,{
    R(0x43db5e0,0,0x1e33b6c,0x1e2f278),R(0x43db678,1,0x1e33948,0x1e2f240),
    R(0x43db710,2,0x1e33b68,0x1e2f208),R(0x43db7a8,3,0x1e33944,0x1e2f1d0),
    R(0x43db840,4,0x1e33b64,0x1e2f198),R(0x43db8d8,5,0x1e33b60,0x1e2f160),R(0x43db970,6,0x1e33940,0x1e2f128)}},
 {0x43e20f8,0x39f,0x1de73e4,0x1e49778,0x1e2ef30,5,{
    R(0x43e3f78,0,0x1e33b5c,0x1e2f080),R(0x43e4010,1,0x1e3393c,0x1e2f048),
    R(0x43e40a8,2,0x1e33b58,0x1e2f010),R(0x43e4140,3,0x1e33938,0x1e2efd8),R(0x43e41d8,4,0x1e33b54,0x1e2efa0)}},
 {0x43e2198,0x3a0,0x1de745c,0x1e496fc,0x1e2eda8,5,{
    R(0x43e4308,0,0x1e33b50,0x1e2eef8),R(0x43e43a0,1,0x1e33934,0x1e2eec0),
    R(0x43e4438,2,0x1e33b4c,0x1e2ee88),R(0x43e44d0,3,0x1e33930,0x1e2ee50),R(0x43e4568,4,0x1e33b48,0x1e2ee18)}},
 {0x43eee98,0x3a1,0x1de74d4,0x1e49680,0x1e2ebe8,6,{
    R(0x43f0758,0,0x1e33b44,0x1e2ed70),R(0x43f07f0,1,0x1e3392c,0x1e2ed38),
    R(0x43f0888,2,0x1e33b40,0x1e2ed00),R(0x43f0920,3,0x1e33928,0x1e2ecc8),
    R(0x43f09b8,4,0x1e33b3c,0x1e2ec90),R(0x43f0a50,7,0x1e34708,0x1e2ec58)}}
};
#undef R
typedef unsigned (*get_fn)(void);
typedef void (*set_fn)(unsigned);
typedef const unsigned *(*cell_fn)(void);

static const struct native *rate_table(unsigned f) {return f>=FMT_HS && f<=FMT_DCI ? rates+f-FMT_HS : NULL;}
static const struct row *row(const struct native *m,unsigned v)
{
    if(m) for(unsigned i=0;i<m->count;i++) if(m->options[i].value==v)return m->options+i;
    return NULL;
}
static unsigned r32(uintptr_t x){unsigned v;memcpy(&v,(const void *)x,sizeof(v));return v;}
static uintptr_t rp(uintptr_t x){uintptr_t v;memcpy(&v,(const void *)x,sizeof(v));return v;}
static unsigned get(uintptr_t b,unsigned a){return ((get_fn)(b+a))();}
extern int ramfx_og4_guard_matches(uintptr_t, unsigned, uintptr_t, uintptr_t);
static int check_parent(uintptr_t b,const struct native *m,int reading)
{
    uintptr_t a=b+m->parent;
    uintptr_t setter=rp(a+0x80);
    return r32(a+0x64)==m->pid && rp(a+0x78)==b+m->get && rp(a+0xa8)==b+m->block &&
           (setter==b+m->set || (reading && ramfx_og4_guard_matches(b,m->parent,b+m->set,setter)));
}
static int anchored(uintptr_t b,const struct native *m)
{
    return check_parent(b,m,0);
}
/* Both native PAL 100p rows must match the same table used for recording setup. */
uintptr_t ramfx_record_100p_show_slot(uintptr_t base, unsigned format_id)
{
    if (format_id != FMT_HS && format_id != FMT_S) return 0;
    const struct native *model = rate_table(format_id);
    const struct row *option = row(model, 6);
    if (!option) return 0;
    uintptr_t address = base + option->va;
    if (r32(address + 0x40) != option->value || r32(address + 0x44) != model->pid ||
        rp(address + 0x38) != base + option->show || rp(address + 0x78) != base + option->block)
        return 0;
    return address + 0x38;
}

static int set(uintptr_t b,const struct native *m,unsigned v)
{
    const struct row *s=row(m,v);
    if(!s || !anchored(b,m))return 0;
    if(get(b,m->get)==v)return 1;
    uintptr_t a=b+s->va;
    if(r32(a+0x40)!=v || r32(a+0x44)!=m->pid || !*(const unsigned char *)(a+0x22) ||
       rp(a+0x38)!=b+s->show || rp(a+0x78)!=b+s->block ||
       !get(b,s->show) || get(b,m->block) || get(b,s->block)) return 0;
    ((set_fn)(b+m->set))(v);
    return get(b,m->get)==v;
}

unsigned ramfx_record_resolution(unsigned f)
{
    return f==FMT_HD || f==FMT_SI_HD ? RES_FHD :
           f==FMT_DCI ? RES_DCI : rate_table(f) ? RES_UHD : 3;
}
static unsigned family(unsigned f)
{
    return f==FMT_HS ? 1 : f==FMT_S || f==FMT_HD ? 2 :
           f==FMT_SI || f==FMT_DCI || f==FMT_SI_HD ? 3 : 0;
}
unsigned ramfx_record_equivalent(unsigned f,unsigned res)
{
    if(!family(f))return 0;
    for(unsigned i=FMT_HS;i<=FMT_DCI;i++)
        if(ramfx_record_resolution(i)==res && family(i)==family(f)) return i;
    return 0;
}
unsigned ramfx_record_formats(unsigned res,unsigned *out)
{
    unsigned n=0;
    for(unsigned f=FMT_HS;f<=FMT_DCI;f++)
        if(ramfx_record_resolution(f)==res)out[n++]=f;
    return n;
}
unsigned ramfx_record_rates(unsigned f,unsigned region,unsigned *out)
{
    if(region>1 || !rate_table(f))return 0;
    const unsigned order[]={4,7,3,2,1,0};
    unsigned n=0;
    for(unsigned i=0;i<sizeof(order)/sizeof(*order);i++){
        unsigned v=order[i];
        if(((v==4 || v==2 || v==0) && region==1) ||
           ((v==3 || v==1) && region==0) || !row(rate_table(f),v))continue;
        out[n++]=v;
    }
    return n;
}
int ramfx_record_rate_ok(unsigned f,unsigned region,unsigned rate)
{
    unsigned v[6]; unsigned n=ramfx_record_rates(f,region,v);
    for(unsigned i=0;i<n;i++) if(v[i]==rate)return 1;
    return 0;
}
const char *ramfx_record_resolution_label(unsigned r)
{
    const char *s[]={"Full HD 1920x1080","4K UHD 3840x2160","4K DCI 4096x2160"};
    return r<3 ? s[r] : "Unsupported resolution";
}
const char *ramfx_record_format_label(unsigned f)
{
    const char *s[]={"XAVC HS 4K","XAVC S 4K","XAVC S HD","XAVC S-I 4K","XAVC S-I HD","XAVC S-I DCI 4K"};
    return rate_table(f) ? s[f-FMT_HS] : "Unsupported codec";
}
const char *ramfx_record_rate_label(unsigned v)
{
    const char *s[]={"59.94p","50p","29.97p","25p","23.98p","119.88p","100p","24.00p"};
    return v<8 ? s[v] : "Unsupported frame rate";
}

int ramfx_record_read(uintptr_t b,struct ramfx_record_state *s)
{
    if(!b || !s)return 0;
    const unsigned *region=((cell_fn)(b+0x293dc78u))();
    if(!region || *region>1 || !check_parent(b,&format,1))return 0;
    const unsigned f=get(b,format.get);
    const struct native *m=rate_table(f);
    if(!m || !check_parent(b,m,1))return 0;
    s->region=*region; s->format=f; s->rate=get(b,m->get);
    return 1;
}

static int still_or_movie(uintptr_t b)
{
    const unsigned *general=((cell_fn)(b+0x293c9e4u))();
    const unsigned *expo=((cell_fn)(b+0x294e2c0u))();
    /* Native setters can safely preset the Movie tuple from Still. */
    return general && expo && *general <= 1 && *expo != 2;
}

const char *ramfx_record_apply(uintptr_t b,const struct ramfx_record_state *start,unsigned f,unsigned rate)
{
    if(ramfx_og_active() || ramfx_os_state())return "Set OG and OS to Stock first";
    if(!b || !still_or_movie(b)) return "Switch to Still or Movie";
    struct ramfx_record_state now;
    if(!ramfx_record_read(b,&now) || !start || now.region!=start->region ||
        now.format!=start->format || now.rate!=start->rate) return "Settings changed; reopen";
    if(!ramfx_record_rate_ok(f,now.region,rate))return "Unsupported combination";
    const struct native *target=rate_table(f),*previous=rate_table(now.format);
    if(!anchored(b,target))return "Recording table mismatch";
    unsigned saved_target=get(b,target->get);
    if(!row(target,saved_target) || !row(previous,now.rate))return "Cannot verify rollback base";
    if(set(b,&format,f) && set(b,target,rate) && get(b,format.get)==f &&
        get(b,target->get)==rate) {
        fprintf(stderr,"FX30_RAMFX_RECORD fmt=%u/%u rate=%u/%u region=%u\n",
                now.format,f,now.rate,rate,now.region);
        return NULL;
    }
    /* Restore only fields owned by the transaction; never change TV System. */
    struct ramfx_record_state failed;
    if(!ramfx_record_read(b,&failed) || failed.region!=now.region ||
       (failed.format!=now.format && failed.format!=f))return "Check native settings";
    int restored=1;
    if(failed.format==f && f!=now.format)restored=set(b,target,saved_target);
    if(!set(b,&format,now.format) || !set(b,previous,now.rate) ||
       !ramfx_record_read(b,&failed) || failed.format!=now.format || failed.rate!=now.rate ||
       get(b,target->get)!=saved_target || !restored) return "Check native settings";
    return "Rejected; original restored";
}

