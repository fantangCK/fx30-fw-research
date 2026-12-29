#include "contracts.h"
#include "features.h"
#include "external_flash/reference.h"
#include "external_flash/anchors.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    FlashEvidence ref=flash_reference_601();
    assert(ref.fired==FLASH_YES && ref.full_frame_sync==FLASH_UNKNOWN);
    assert(ref.ttl_metering==FLASH_NO && ref.preflash==FLASH_NO);
    assert(ref.menu_stable==FLASH_NO && ref.exif_reports_flash==FLASH_NO);
    assert(sizeof fx30_flash_cp_points/sizeof fx30_flash_cp_points[0]==10);
    for(size_t i=1;i<sizeof fx30_flash_test_chain/sizeof fx30_flash_test_chain[0];i++)
        assert(fx30_flash_test_chain[i]!=fx30_flash_test_chain[i-1]);
    Fx30FlashEvidence flash={0};
    assert(fx30_flash_first_gap(&flash)==FX30_FLASH_LAYER_MENU);
    for(unsigned i=0;i<=(unsigned)FX30_FLASH_LAYER_EXPOSURE_SYNC;i++)
        flash.layer[i]=FX30_FLASH_STATE_PRESENT;
    assert(fx30_flash_core_evidence_complete(&flash));
    flash.layer[FX30_FLASH_LAYER_HOTSHOE]=FX30_FLASH_STATE_CONTRADICTED;
    assert(!fx30_flash_core_evidence_complete(&flash));
    assert(fx30_flash_first_gap(&flash)==FX30_FLASH_LAYER_HOTSHOE);
    assert(fx30_flash_ideal_common_window_us(66667,59600)==7067);
    assert(fx30_flash_ideal_common_window_us(33333,59600)==0);
    assert(!strcmp(fx30_flash_layer_name(FX30_FLASH_LAYER_TTL_PREFLASH),"TTL/preflash"));
    const uint8_t pixels[]={0,0,255,255,99,0,128,128,255};
    Y8Frame f={pixels,sizeof pixels,4,2,5};
    uint32_t d[512];
    assert(waveform(f,d,2,512));
    assert(d[510]==3 && d[1]==3 && d[254]==1 && d[255]==1);
    unsigned total=0;
    for(int i=0;i<512;i++) total+=d[i];
    assert(total==8 && !d[312] && !d[313]);
    assert(!waveform(f,d,2,511) && !waveform(f,d,0,512));
    f.bytes--; assert(!waveform(f,d,2,512) && d[1]==3);
    f.stride=SIZE_MAX; assert(!valid_y8(f));
    Rect a={12,40,1920,1280},g;
    assert(og_guide(a,16,9,&g) && g.x==12 && g.y==140 && g.w==1920 && g.h==1080);
    assert(og_guide(a,9,16,&g) && g.x==612 && g.y==40 && g.w==720 && g.h==1280);
    assert(og_guide(a,239,100,&g) && g.h==803 && g.y==278);
    assert(!og_guide(a,0,1,&g) && !og_guide((Rect){UINT32_MAX,0,1,1},1,1,&g));
    puts("OK: waveform, Open Gate guides");
}
