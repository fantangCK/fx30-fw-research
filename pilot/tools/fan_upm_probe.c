#include "../modules/fan/upm_read.h"
#include <stdio.h>
int sdb_probe_main(const void *api,const char *args,char *out,size_t n)
{
    (void)api; (void)args;
    struct fan_osal s;
    if (!fan_upm_matches()) return -2;
    if (!fan_bind_osal(&s)) return -1;
    int mode=fan_bo_get(&s,2), heat=-1,rec=-1,policy=-1;
    if (mode>=0) {
        heat=fan_bo_get(&s,61);
        rec=fan_bo_get(&s,70);
        policy=fan_bo_get(&s,71);
    }
    snprintf(out,n,"BO mode=%d heat=%d rec=%d policy=%d",mode,heat,rec,policy);
    return 0;
}
