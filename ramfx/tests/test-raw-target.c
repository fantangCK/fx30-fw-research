#include "../modules/raw/raw-target.h"
#include <assert.h>
#include <string.h>
static uint32_t available, single, raw, output;
uint32_t ramfx_still_format(uintptr_t b) { (void)b; return output; }
uint32_t ramfx_raw_available(uintptr_t b) { (void)b; return available; }
int ramfx_burst_selected(uintptr_t b,uint32_t v) { (void)b; return single && v==4; }
int ramfx_raw_selected(uintptr_t b,uint32_t v) { (void)b; return raw==v; }
int main(void) {
    const uint32_t formats[]={5,0,1,5,1,2,UINT32_MAX};
    const uint32_t outputs[]={3,0,3,1,4,2,5,UINT32_MAX};
    for(unsigned j=0;j<sizeof(outputs)/sizeof(*outputs);j++) {
        output=outputs[j];
        for(available=0;available<2;available++)
            for(single=0;single<2;single++)
                for(unsigned i=0;i<sizeof(formats)/sizeof(*formats);i++) {
                    raw=formats[i];
                    assert(!strcmp(ramfx_raw_target(0),available && single && output<=2 && raw<=1 ? "A000":"Stock"));
                }
    }
    return 0;
}
