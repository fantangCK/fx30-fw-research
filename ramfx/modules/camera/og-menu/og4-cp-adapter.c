#include "og4-menu-transaction.h"
#if RAMFX_OG4_HS422_LAB
#include "og4-hs50.h"
#endif
extern int ramfx_og_encoder(int op);
extern int ramfx_og_output_cp(int op);
extern int ramfx_og_preview_cp(int op);
static int cp(enum og4_stage stage,int op)
{
    switch(stage) {
    case OG4_OUTPUT: return ramfx_og_output_cp(op);
    case OG4_PREVIEW: return ramfx_og_preview_cp(op);
    case OG4_SENSOR: return ramfx_og_output_cp(4+op);
    case OG4_ENCODER: return ramfx_og_encoder(op);
    default: return -1;
    }
}
/* Keep the first failed stage across the reverse rollback. */
static struct og4_tx state;
extern const char *ramfx_l16_detail(void);
static const char *failure_detail;
static int failed=OG4_COUNT;
static int live_error=OG4_COUNT;
static const char *const names[]={"L5","L16","L19","S16","profile"};
const char *ramfx_og4_issue(void){return live_error==OG4_OUTPUT?ramfx_l16_detail():names[live_error];}
const char *ramfx_og4_failure(void){
    static const char *const labels[]={"OG failed L5","OG failed L16","OG failed L19","OG failed S16","OG failed, verify Stock"};
    return failed==OG4_OUTPUT && failure_detail?failure_detail:labels[failed];
}
static int attempt(enum og4_stage stage,int op){
    int rc=cp(stage,op);
    if(rc && failed==OG4_COUNT){failed=stage;if(stage==OG4_OUTPUT)failure_detail=ramfx_l16_detail();}
    return rc;
}
static int check(void *ctx,enum og4_stage stage,int on)
{
    (void)ctx;
    return on || !state.attempted ? attempt(stage,on ? 3 : 2) : cp(stage,2);
}
static int set(void *ctx,enum og4_stage stage,int on)
{
    (void)ctx;
    return attempt(stage,on ? 1 : 0);
}

static const struct og4_backend ops={check,set,0};
extern int ramfx_og57_select(int),ramfx_og57_selected(void);
static void adopt_target_stages(void)
{
    if(state.attempted)return;
    const unsigned all=(1u<<OG4_COUNT)-1;
    int initial=ramfx_og57_selected();
    unsigned adopt=0;
    for(unsigned k=0;k<2;k++){
        int variant=k? !initial:initial;
        unsigned stock=0;
        adopt=0;
        if(ramfx_og57_select(variant))continue;
#if RAMFX_OG4_HS422_LAB
        if(ramfx_og50_recover_order())continue;
#endif
        for(unsigned i=0;i<OG4_COUNT;i++){
            if(!cp((enum og4_stage)i,2)){
                stock|=1u<<i;
                continue;
            }
            if(!cp((enum og4_stage)i,3))adopt|=1u<<i;
        }
#if RAMFX_OG4_HS422_LAB
        /* A new session has no ownership record. Never claim a partial design. */
        if(adopt!=all)adopt=0;
#endif
        if(adopt || stock==all)break;
    }
    if(adopt){
        state.attempted=adopt;
        state.state=OG4_RECOVERY;
    }else
        (void)ramfx_og57_select(initial);
}
#if RAMFX_OG4_HS422_LAB
int ramfx_og50_ready(void){return state.state==OG4_ON && state.attempted==((1u<<OG4_COUNT)-1);}
#endif
int ramfx_og4_owned(void){return state.attempted!=0;}
int ramfx_og4_status(void){
    live_error=OG4_COUNT;
    if(state.state==OG4_RECOVERY){
        for(unsigned i=0;i<OG4_COUNT;i++)
            if(state.attempted & (1u<<i)){live_error=i;break;}
        return -2;
    }
    int on=state.state==OG4_ON;
    for(int i=0;i<OG4_COUNT;i++)
        if(cp(i,2+on)){live_error=i;return on?-2:-1;}
    return on;
}
int ramfx_og4_candidate_select(int enable){
    failure_detail=0;
    failed=OG4_COUNT;
    if(!enable)adopt_target_stages();
    int rc=og4_menu_set(&state,&ops,enable);
    if(rc)return rc;
    if(ramfx_og4_status()==enable)return 0;
    failed=live_error;
    if(enable && !og4_menu_set(&state,&ops,0) && ramfx_og4_status()==0)return -1;
    return -2;
}
