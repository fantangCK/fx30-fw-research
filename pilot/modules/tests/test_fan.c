#include "../fan/pilot_fan.c"
#include <assert.h>
#include <stdio.h>
static unsigned val,writes,reject;
static unsigned get(void){return val;}
static void set(unsigned id){assert(id>=0x9fd && id<=0xa00); writes++; if(!reject) val=id-0x9fd;}
int main(void){
    policy=get; set_row=set;
    change(confirm,NULL); options->value=4; change(options,NULL); assert(!writes);
    options->value=2; change(options,NULL); assert(val==1 && baseline==0);
    change(confirm+1,NULL); assert(val==3); change(options+2,NULL); assert(val==0 && baseline==4);
    reject=1; options->value=3; change(options,NULL); assert(!val && baseline==4);
    reject=0; change(confirm+1,NULL); val=2; change(options+2,NULL); assert(val==2);
    puts("OK: fan policy, cancel, confirm, readback and restore guards");
}
