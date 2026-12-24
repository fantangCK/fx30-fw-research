#include "../video-rates.h"
// FX30 6.01 NTSC 23.98/29.97p and PAL 25p/50p. Recording changes run on the native UI thread.
// The user changes mode with MODE. Never start/restart Movie from a callback.
#include "../../features.h"
#include <stdint.h>
extern int ramfx_og4_status(void),ramfx_og4_owned(void),ramfx_og4_candidate_select(int);
extern int ramfx_og57_select(int),ramfx_og57_selected(void);
extern int ramfx_og4_guard_apply(uintptr_t),ramfx_og4_guard_restore(void),ramfx_og4_guard_active(void);
static uintptr_t fw;
typedef const volatile unsigned *(*cell)(void);
typedef unsigned (*getter)(void);
static unsigned value(unsigned off){
    const volatile unsigned *p=fw?((cell)(fw+off))():0;
    return p?*p:~0u;
}
static unsigned get(unsigned off){return ((getter)(fw+off))();}
static int mode_id(void){
    unsigned id=value(0x293c9e4);
    return id<2?(int)id:-1;
}
int ramfx_og_region(void){return (int)value(0x293dc78);}
struct quality_spec { unsigned rate,qget,qset,count; const unsigned *values; };
static const unsigned quality24[]={22,18,16};
static const unsigned quality25[]={22,18,14},quality50[]={8,13};
static int quality_spec(struct quality_spec *s){
    unsigned format=get(0x1de69f4);
    s->rate=0;s->qget=0;s->qset=0;s->count=0;s->values=0;
    if(format==7){
        s->rate=get(0x1de72f4);
        if(!ramfx_og_rate_ok(ramfx_og_region(),s->rate,ramfx_og57_selected()))return -74;
        if(s->rate==4){
            s->qget=0x1de7894;s->qset=0x1e4a464;s->count=3;s->values=quality24;
        }else if(s->rate==1){
            s->qget=0x1de77a4;s->qset=0x1e4a55c;s->count=2;s->values=quality50;
        }else if(s->rate==2 || s->rate==3){
            s->qget=0x1de781c;s->qset=0x1e4a4e0;s->count=3;s->values=quality25;
        }else return -74;
        return 0;
    }
    if(format==6){
        /* HEVC opens with the CP output size, so the HEVC comb rows and the
         * MP4 track height are aligned by ramfx_hs_geom_* in apply_impl. */
        s->rate=get(0x1de727c);
        return 0;
    }
    /* Every codec (XAVC HS / S / S-I alike) shares the same CP output
     * geometry, so no codec gate and no quality table is required here. */
    return 0;
}
static int profile(void){
    if(ramfx_os_state()!=0)return -82;
    if((unsigned)ramfx_og_region()>1)return -79;
    unsigned expo=value(0x294e2c0);
    if(expo==2 || expo==~0u)return -71;
    struct quality_spec s;
    int rc=quality_spec(&s);
    if(rc)return rc;
    if(!s.count)return 0;   /* codec has no native quality table; 4K OG is geometry-only */
    unsigned q=get(s.qget);
    for(unsigned i=0;i<s.count;i++)if(q==s.values[i])return 0;
    return -75;
}
int ramfx_og_active(void){return ramfx_og4_owned();}
int ramfx_og_mode(void){
    if(!fw)return -1;
    if(!ramfx_og4_owned() && ramfx_os_state()>0)return RAMFX_OG_STOCK;
    int status=ramfx_og4_status();
    if(status!=1)return status;
    if(profile())return -2;
    if(mode_id()!=1)return -3;
    return ramfx_og57_selected()?RAMFX_OG_57K:RAMFX_OG_S4K;
}
int ramfx_og_apply(int enable);
static int apply_impl(int enable,int want57){
    if(!enable && !ramfx_og4_owned()){
        ramfx_hs_geom_restore();
        if(ramfx_og4_guard_active())return ramfx_og4_guard_restore()?-86:0;
        return ramfx_og_mode()==0?0:-81;
    }
    /* Install or restore before the next Movie pipeline is constructed. */
    if(mode_id()!=0)return -83;
    if(enable && ramfx_og4_owned())return -81;
    if(enable){
        if(ramfx_og57_select(want57))return -81;
        int rc=profile();
        if(rc)return rc;
        if(ramfx_og4_guard_apply(fw))return -85;
        rc=ramfx_og4_candidate_select(1);
        if(rc){
            if(rc==-2)return -81;
            int guard_rc=ramfx_og4_guard_restore();
            if(guard_rc)return -86;
            return -80;
        }
        if(get(0x1de69f4)==6 && !ramfx_og57_selected()){
            int geom=ramfx_hs_geom_apply();
            if(geom){
                ramfx_og4_candidate_select(0);
                ramfx_og4_guard_restore();
                return geom==-1?-87:geom==-2?-78:-88;
            }
        }
        return 1;
    }
    int rc=ramfx_og4_candidate_select(0);
    if(rc==-2)return -81;
    if(rc)return -80;
    if(ramfx_og4_guard_restore())return -86;
    ramfx_hs_geom_restore();
    return 0;
}
int ramfx_og_apply(int enable){return apply_impl(enable,0);}
int ramfx_og_apply57(int enable){return apply_impl(enable,1);}
int ramfx_og_quality(int choice,int apply){
    int mode=ramfx_og_mode();
    if(choice<0 || (mode!=RAMFX_OG_S4K && mode!=RAMFX_OG_57K))return 0;
    struct quality_spec s;
    if(quality_spec(&s) || (unsigned)choice>=s.count)return 0;
    unsigned q=s.values[choice];
    if(apply && get(s.qget)!=q)((void(*)(unsigned))(fw+s.qset))(q);
    return get(s.qget)==q;
}
int ramfx_og4_init(uintptr_t base)
{
    fw = base;
    return fw ? 0 : -1;
}
