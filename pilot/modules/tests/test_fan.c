#include "../fan/pilot_fan.c"
#include <assert.h>
#include <stdio.h>
static unsigned char image[0x2000];
static unsigned writes, fail_verify, reject;
static void put(uintptr_t a,uint64_t v,size_t n){memcpy(image+(a-FAN_PARENT),&v,n);}
static PilotStatus read_mem(uintptr_t a,void *out,size_t n){
    if(fail_verify && writes==1 && a==FAN_GATE) return PILOT_STATUS_SYSTEM;
    memcpy(out,image+(a-FAN_PARENT),n);return PILOT_STATUS_OK;
}
static PilotStatus patch(uintptr_t a,const void *from,const void *to,size_t n){
    assert(a==FAN_GATE && n==1);unsigned char *v=image+(a-FAN_PARENT);
    if(reject || *v!=*(const unsigned char *)from)return PILOT_STATUS_CONFLICT;
    writes++;*v=*(const unsigned char *)to;return PILOT_STATUS_OK;
}
int main(int argc,char **argv){
    const PilotApi api={.memory_read=read_mem,.memory_patch=patch};
    assert(fan_page[0].kind==PILOT_UI_OPT_SUBMENU && fan_page[0].sub_count==1);
    assert(fan_page[0].sub_options[0].on_change==fan_policy);
    fan_policy(&cooling[0],NULL);
    assert(!strcmp(cooling[0].action_text,"Unavailable") && !writes);
    if(argc==2){
        FILE *f=fopen(argv[1],"rb");assert(f);
        assert(!fseek(f,FAN_PARENT-0x10000,SEEK_SET));
        assert(fread(image,1,sizeof image,f)==sizeof image);fclose(f);
        assert(expose_fan(&api,0)==PILOT_STATUS_OK && writes==1);
        puts("OK: stock FX30 appFw native Fan Control row 0xa00");return 0;
    }
    put(FAN_PARENT+0x54,4,4);put(FAN_PARENT+0x58,FAN_ROWS,8);put(FAN_PARENT+0x64,0x603,4);
    put(FAN_PARENT+0x78,0x1dfdf6c,8);put(FAN_PARENT+0x88,0x1e4f048,8);
    for(unsigned i=0;i<4;i++){
        uintptr_t r=FAN_ROWS+i*0x98; put(r,0x9fd+i,4);put(r+0x40,i,4);put(r+0x44,0x603,4);
        put(r+0x38,0x1e34708,8);put(r+0x78,0x1dfdf34-i*0x38,8);put(r+0x22,i<3,1);
    }
    assert(expose_fan(&api,0)!=PILOT_STATUS_OK && !writes);
    put(FAN_GATE-0x22+4,0x21c6811,4);put(FAN_GATE,2,1);
    assert(expose_fan(&api,0)==PILOT_STATUS_CONFLICT && !writes);
    put(FAN_GATE,0,1);reject=1;assert(expose_fan(&api,0)==PILOT_STATUS_CONFLICT && !writes);
    reject=0;fail_verify=1;assert(expose_fan(&api,0)==PILOT_STATUS_SYSTEM && writes==2 && match(&api,FAN_GATE,0,1));
    fail_verify=0;assert(expose_fan(&api,0)==PILOT_STATUS_OK && writes==3);
    assert(expose_fan(&api,0)==PILOT_STATUS_OK && writes==3);
    puts("OK: native Fan Control fourth row, foreign/rejected, rollback, idempotent");
}
