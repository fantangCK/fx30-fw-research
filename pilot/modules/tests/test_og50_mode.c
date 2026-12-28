#if !PILOT_OG_UNIFIED
#define PILOT_OG50_LAB 1
#endif
#include "../videomodel/pilot_videomodel.c"
#include <assert.h>
int main(void) {
#if PILOT_OG50_LAB
    assert(use_pal50(0,1,6,1) && !use_pal50(1,1,6,1));
    assert(!use_pal50(0,0,6,4) && !use_pal50(0,1,7,1) && !use_pal50(0,1,6,3));
    assert(og_quality(&bank_hs50,12) && og_quality(&bank_hs50,21) && og_quality(&bank_hs50,26));
    assert(!og_quality(&bank_hs50,8) && !og_quality(&bank_hs50,9) && !og_quality(&bank_hs50,16));
    pal50_fault=1; assert(transition_locked(VM_OG4K)==-45); pal50_fault=0;
#endif
    puts("OK: PAL 50p routing, quality and recovery latch");
}
