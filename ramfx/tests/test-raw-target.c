#include "../modules/features/raw-target.h"
#include <assert.h>
#include <string.h>
static uint32_t available, single, raw;
uint32_t ramfx_raw_available(uintptr_t b) { (void)b; return available; }
int ramfx_burst_selected(uintptr_t b,uint32_t v) { (void)b; return single && v==4; }
int ramfx_raw_selected(uintptr_t b,uint32_t v) { (void)b; return raw==v; }
int main(void) {
    const uint32_t formats[]={5,0,1,5,1,2,UINT32_MAX};
    for(available=0;available<2;available++)
        for(single=0;single<2;single++)
            for(unsigned i=0;i<sizeof(formats)/sizeof(*formats);i++) {
                raw=formats[i];
                assert(!strcmp(ramfx_raw_target(0),available && single && raw<=1 ? "A000":"Stock"));
            }
    return 0;
}
