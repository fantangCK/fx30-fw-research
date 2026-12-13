#include <assert.h>
#include <string.h>
#include "../../../modules/features/features.h"
static int og, os_rc, calls;
int ramfx_og_apply(int on) { og=on; return 0; }
int ramfx_og_active(void) { return og; }
int ramfx_hd_os(int on) { (void)on; calls++; return os_rc; }
int main(void) {
    assert(ramfx_og_select(1)==0);
    assert(!strcmp(ramfx_os_select(1),"Restore OG first") && !calls);
    assert(ramfx_og_select(0)==0 && ramfx_os_select(1)==0 && ramfx_os_state()==1);
    assert(!strcmp(ramfx_og_select(1),"Restore HD OS first") && !og);
    assert(ramfx_os_select(0)==0 && ramfx_os_state()==0);
    os_rc=-2;
    assert(!strcmp(ramfx_os_select(1),"Cold boot required") && ramfx_os_state()==-1);
    int prior=calls;
    assert(!strcmp(ramfx_os_select(0),"Cold boot required") && calls==prior);
    assert(!strcmp(ramfx_og_select(1),"Cold boot required"));
    ramfx_cl_select(2);
#ifdef RAMFX_LOOK_LABEL_PREVIEW
    assert(ramfx_cl_current()==2);
#else
    assert(ramfx_cl_current()==0);
#endif
}
