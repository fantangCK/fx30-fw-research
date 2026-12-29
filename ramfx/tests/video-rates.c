#include "../modules/features.h"
#include "../modules/camera/video-rates.h"
#include <assert.h>
int main(void) {
    const unsigned masks[] = {0x15, 0x0a, 0};
    for (unsigned region=0; region<3; ++region) {
        for (unsigned rate=0; rate<8; ++rate) {
            int ok=(masks[region] >> rate) & 1;
            /* The legacy 29.97p quality descriptor still exists, but neither
             * OG entry gate allows that recording rate on FX30 6.01. */
            int low=ok && rate>=3;
            int og4=low || (region==1 && rate==1);
            assert(ramfx_hd_os_rate_ok(region,rate)==ok);
            assert(ramfx_og_rate_ok(region,rate,0)==og4);
            assert(!!ramfx_quality_match(0,0,7,region,rate)==ok);
            assert(ramfx_og_rate_ok(region,rate,1)==low);
            assert(!!ramfx_quality_match(RAMFX_OG_S4K,0,7,region,rate)==(ok && rate!=0));
            assert(!!ramfx_quality_match(RAMFX_OG_57K,0,7,region,rate)==(ok && rate>=2));
            assert(!!ramfx_quality_match(0,1,8,region,rate)==ok);
        }
    }
}
