#if !PILOT_OG_UNIFIED
#define PILOT_OG50_LAB 1
#endif
#include "../videomodel/pilot_videomodel.c"
#include <assert.h>
int main(void) {
#if PILOT_OG50_LAB
#if PILOT_OG_UNIFIED
    og_proxy=1; pal50_active=1;
    assert(route_matches(6,1,1) && route_matches(7,1,1) && route_matches(7,1,3));
    assert(!route_matches(6,0,4) && !route_matches(7,1,4) && !route_matches(6,1,3));
    assert(og_quality(&bank_hs50,12) && og_quality(&bank_hs50,21) && og_quality(&bank_hs50,26));
#if PILOT_OG_HS200_LAB
    assert(og_quality(&bank_hs50,8));
#else
    assert(!og_quality(&bank_hs50,8));
#endif
    assert(!og_quality(&bank_hs50,9));
#if PILOT_OG_HS100_LAB
    assert(og_quality(&bank_hs50,16));
#else
    assert(!og_quality(&bank_hs50,16));
#endif
    pal50_active=0; assert(!og_quality(&bank_hs50,16)); og_proxy=2;
    pal50_fault=1; assert(transition_locked(VM_OG4K)==-45); pal50_fault=0;
#else
    assert(use_pal50(0,1,6,1) && !use_pal50(1,1,6,1));
    assert(!use_pal50(0,0,6,4) && !use_pal50(0,1,7,1) && !use_pal50(0,1,6,3));
    assert(og_quality(&bank_hs50,12) && og_quality(&bank_hs50,21) && og_quality(&bank_hs50,26));
    assert(!og_quality(&bank_hs50,8) && !og_quality(&bank_hs50,9) && !og_quality(&bank_hs50,16));
    pal50_fault=1; assert(transition_locked(VM_OG4K)==-45); pal50_fault=0;
#endif
#endif
    puts("OK: PAL 50p routing, quality and recovery latch");
}
