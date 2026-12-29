#include "../video-rates.h"
// FX30 6.01 NTSC 23.98p and PAL 25p/50p. Recording changes run on the native UI thread.
// The user changes mode with MODE. Never start/restart Movie from a callback.
#include "../../features.h"
#include <stdint.h>
extern int ramfx_og4_status(void),ramfx_og4_owned(void),ramfx_og4_candidate_select(int);
extern int ramfx_og57_select(int),ramfx_og57_selected(void);
extern int ramfx_og4_guard_apply(uintptr_t),ramfx_og4_guard_restore(void),ramfx_og4_guard_active(void);
extern int ramfx_hs200m_sync(void);
extern int ramfx_og57_pbblock(int);
static uintptr_t fw;
#if RAMFX_OG4_HS422_LAB
#include "og4-hs50.h"
/* Retain table identity even if live settings change before teardown. */
static int ordered50;
int ramfx_og50_ordered(void){return ordered50;}
int ramfx_og50_live(void){
    return ordered50 && !ramfx_og57_selected() && !ramfx_og50_fault() &&
        ((!ramfx_og4_owned() && !ramfx_og4_guard_active()) || ramfx_og50_guard_intact(fw)) &&
        og50_route(fw,ramfx_og50_sample)==1;
}
/* Explicit Reset after state loss: identify the full encoder design. */
extern int ramfx_og_encoder(int);
int ramfx_og50_recover_order(void){
    if(ramfx_og4_owned())return -1;
    ordered50=0;
    if(!ramfx_og_encoder(2) || !ramfx_og_encoder(3))return 0;
    if(ramfx_og57_selected())return -1;
    ordered50=1;
    if(!ramfx_og_encoder(3))return 0;
    ordered50=0;
    return -1;
}
#endif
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
struct quality_spec { unsigned format,rate,qget,qset,count; const unsigned *values; };
static const unsigned quality24[]={22,18,16};
static const unsigned quality25[]={22,18,14},quality50[]={8,13};
static const unsigned qualityhs24[]={17,24,27};
#if RAMFX_OG4_HS422_LAB
static const unsigned qualityhs50[]={8,12,16,21,26};
#else
static const unsigned qualityhs50[]={12,21,26};
#endif
static int quality_spec(struct quality_spec *s){
    unsigned format=get(0x1de69f4);
#if RAMFX_OG4_HS422_LAB
    if(ordered50 && (format!=6 || !ramfx_og50_live()))return -78;
#endif
    s->format=format;s->rate=0;s->qget=0;s->qset=0;s->count=0;s->values=0;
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
        /* Default HS 4K OG uses 4:2:0; ordered HS50 also retains 4:2:2; the 5.7K
         * oversample keeps its native HS quality path. HS 4K has native
         * 23.98p and 50p rungs, so those are the only 4K OG combinations. */
        if(ramfx_og57_selected())return 0;
        s->rate=get(0x1de727c);
        if(!ramfx_og_rate_ok(ramfx_og_region(),s->rate,0))return -74;
        if(s->rate==4){
            s->qget=0x1de76b4;s->qset=0x1e4a654;s->count=3;s->values=qualityhs24;
        }else if(s->rate==1){
#if RAMFX_OG4_HS422_LAB
            if(!ordered50)return -78;
#endif
            s->qget=0x1de763c;s->qset=0x1e4a6d0;
            s->count=sizeof qualityhs50/sizeof *qualityhs50;s->values=qualityhs50;
        }else return -76;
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
    return s.format==6?-78:-75;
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
static const char *hs_issue;
const char *ramfx_og_hs_issue(void){return hs_issue;}
static int apply_impl(int enable,int want57){
    /* The playback block may exist only while og57 is active. Restore it at
     * the head of every teardown and every 4K activation attempt, before any
     * gate can bail out: a lingering block kills playback system-wide, so no
     * early return is allowed to skip this. */
    if(!enable || !want57)ramfx_og57_pbblock(0);
    if(!enable && !ramfx_og4_owned()){
        if(ramfx_og4_guard_active())return ramfx_og4_guard_restore()?-86:0;
        if(ramfx_og_mode()==0)return 0;
    }
    /* Install or restore before the next Movie pipeline is constructed. */
    if(mode_id()!=0)return -83;
    if(enable && ramfx_og4_owned())return -81;
    if(enable){
        if(ramfx_og57_select(want57))return -81;
#if RAMFX_OG4_HS422_LAB
        if(ramfx_og4_guard_active())return -81;
        int route=want57 ? 0 : og50_route(fw,ramfx_og50_sample);
        if(route<0){hs_issue="OG: Check HS50/Proxy";return -78;}
        ordered50=route;
        if(!ordered50)
#endif
            ramfx_hs200m_sync();
        /* Default: map HS to 4:2:0. Ordered PAL HS50 validates without remapping. */
        hs_issue=0;
        if(!want57){
#if RAMFX_OG4_HS422_LAB
            if(ordered50)hs_issue=ramfx_og50_live()?0:"OG: Check HS50/Proxy";
            else
#endif
                hs_issue=ramfx_hs_quality_420(fw);
            if(hs_issue)return -78;
        }
        int rc=profile();
        if(rc)return rc;
        if(ramfx_og4_guard_apply(fw)){
#if RAMFX_OG4_HS422_LAB
            if(ramfx_og4_guard_active())return -86;
#endif
            return -85;
        }
#if RAMFX_OG4_HS422_LAB
        if(ordered50 && (mode_id()!=0 || profile())){
            hs_issue="OG: Check HS50/Proxy";
            return ramfx_og4_guard_restore() ? -86 : -78;
        }
#endif
        rc=ramfx_og4_candidate_select(1);
        if(rc){
            if(rc==-2)return -81;
            int guard_rc=ramfx_og4_guard_restore();
            if(guard_rc)return -86;
            return -80;
        }
        /* og57 hard-freezes the camera if movie playback starts while active.
         * Without the playback block there is no protection, so a block failure
         * refuses the whole activation and rolls everything back. */
        if(want57){
            int pb=ramfx_og57_pbblock(1);
            if(pb<0){
                ramfx_og4_candidate_select(0);
                int guard_rc=ramfx_og4_guard_restore();
                if(guard_rc)return -86;
                if(pb==-2)return -88;
                if(pb==-3)return -89;
                return -87;
            }
        }
        return 1;
    }
    int rc=ramfx_og4_candidate_select(0);
    if(rc==-2)return -81;
    if(rc)return -80;
    if(ramfx_og4_guard_restore())return -86;
    return 0;
}
#if RAMFX_OG4_HS422_LAB
static int apply_scoped(int enable,int want57){
    int rc=apply_impl(enable,want57);
    if(!ramfx_og4_owned() && !ramfx_og4_guard_active()){
        ordered50=0;
        if(!enable && !rc)ramfx_og50_clear_fault();
    }
    return rc;
}
int ramfx_og_apply(int enable){return apply_scoped(enable,0);}
int ramfx_og_apply57(int enable){return apply_scoped(enable,1);}
#else
int ramfx_og_apply(int enable){return apply_impl(enable,0);}
int ramfx_og_apply57(int enable){return apply_impl(enable,1);}
#endif
int ramfx_og_quality(int choice,int apply){
    int mode=ramfx_og_mode();
    if(choice<0 || (mode!=RAMFX_OG_S4K && mode!=RAMFX_OG_57K))return 0;
    struct quality_spec s;
    if(quality_spec(&s) || (unsigned)choice>=s.count)return 0;
    unsigned q=s.values[choice];
#if RAMFX_OG4_HS422_LAB
    if(ordered50 && apply)return ramfx_og50_change(fw,q);
#endif
    if(apply && get(s.qget)!=q)((void(*)(unsigned))(fw+s.qset))(q);
    return get(s.qget)==q;
}
int ramfx_og4_init(uintptr_t base)
{
    fw = base;
    return fw ? 0 : -1;
}
