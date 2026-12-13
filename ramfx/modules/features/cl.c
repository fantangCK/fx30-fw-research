#include "features.h"
#include <stdio.h>

static int cur_pack;
/* CP engine hook: a future module may export a strong definition; the weak
   stub keeps the menu functional (state-only) until the CP chain lands. */
__attribute__((weak, visibility("default"))) int ramfx_apply_look_pack(int pack)
{
    fprintf(stderr, "FX30_RAMFX_LOOK pack=%d engine=stub\n", pack);
    return -1;
}

int ramfx_cl_current(void)
{
    return cur_pack;
}

void ramfx_cl_select(int pack)
{
#ifdef RAMFX_LOOK_LABEL_PREVIEW
    cur_pack = pack;
    fprintf(stderr, "FX30_RAMFX_LOOK pack=%d engine=label-preview\n", cur_pack);
#else
    if (ramfx_apply_look_pack(pack) == 0)
        cur_pack = pack;
#endif
}
