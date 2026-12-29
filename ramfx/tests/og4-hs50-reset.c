/* Simulate a fresh AP session: the active encoder layout is not known yet. */
#include <assert.h>
#include <stdio.h>
#include "../modules/camera/og-menu/og4-menu-transaction.h"
#include "../modules/camera/og-menu/og4-hs50.h"
extern int ramfx_og4_candidate_select(int),ramfx_og4_owned(void);
static int variant, image, writes;
static unsigned mask;
int ramfx_og57_select(int v){variant=v;return 0;}
int ramfx_og57_selected(void){return variant;}
const char *ramfx_l16_detail(void){return "fixture";}
static int probe(enum og4_stage s,int op){
    unsigned bit=1u<<s;
    if(op==2)return (mask & bit)!=0;
    int layout=variant ? 2 : ramfx_og50_ordered();
    int mismatch=!(mask & bit) || (s==OG4_ENCODER && image!=layout);
    if(op==3)return mismatch;
    assert(op==0 && !mismatch && image==layout);
    mask &= ~bit;
    ++writes;
    return 0;
}
int ramfx_og_encoder(int op){return probe(OG4_ENCODER,op);}
int ramfx_og_output_cp(int op){return op>=4?probe(OG4_SENSOR,op-4):probe(OG4_OUTPUT,op);}
int ramfx_og_preview_cp(int op){return probe(OG4_PREVIEW,op);}
int main(void){
    unsigned all=(1u<<OG4_COUNT)-1;
    assert(!ramfx_og4_candidate_select(0) && !writes);
    image=1;
    for(mask=1;mask<all;mask++){
        assert(ramfx_og4_candidate_select(0) && !writes && !ramfx_og4_owned());
    }
    image=3;assert(ramfx_og4_candidate_select(0) && !writes && !ramfx_og4_owned());
    for(image=0;image<3;image++){
        mask=all;writes=0;
        assert(!ramfx_og4_candidate_select(0) && writes==OG4_COUNT && !mask);
        assert(!ramfx_og4_owned() && !ramfx_og50_ready());
        assert(!ramfx_og4_candidate_select(0) && writes==OG4_COUNT);
    }
    puts("OG4 layout recognition and explicit Reset: OK");
}
