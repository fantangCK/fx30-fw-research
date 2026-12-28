#include "../modules/checks/upm_heat.h"
#include <stdio.h>
int sdb_probe_main(const void *api,const char *args,char *out,size_t n){
 (void)api;(void)args;
 size_t len=0;
 for(unsigned i=0;i<19 && len+40<n;i++){
    struct heat_sample r;
    if(!heat_get(i,&r))return -1;
    len+=snprintf(out+len,n-len,"%u: %u %u %u %u\n",i,r.fields[0],r.fields[1],r.fields[2],r.fields[3]);
 }
 return 0;
}
