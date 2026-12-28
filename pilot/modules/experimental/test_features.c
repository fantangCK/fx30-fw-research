#include "contracts.h"
#include "features.h"
#include "external_flash/reference.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    FlashEvidence ref=flash_reference_601();
    assert(ref.fired==FLASH_YES && ref.full_frame_sync==FLASH_UNKNOWN);
    assert(ref.ttl_metering==FLASH_NO && ref.preflash==FLASH_NO);
    assert(ref.menu_stable==FLASH_NO && ref.exif_reports_flash==FLASH_NO);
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
