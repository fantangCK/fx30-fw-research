#include "../raw/adc14_state.h"
#include "../looks/state.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    uint32_t line[16]; memcpy(line,stock_line,sizeof line);
    assert(!strcmp(adc_state(line),"Stock table"));
    line[2]=0xa000; assert(!strcmp(adc_state(line),"A000 candidate"));
    line[1]=line[2]=0xa100; assert(!strcmp(adc_state(line),"A100 control"));
    line[15]^=1; assert(!strcmp(adc_state(line),"Unknown table"));
    uint8_t buf[128]={0}; memcpy(buf+30,index601,52);
    assert(!strcmp(looks_state(buf),"Stock index")); buf[30]++;
    assert(!strcmp(looks_state(buf),"Index differs")); puts("OK: CP probe classifiers");
}
