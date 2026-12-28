#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "../modules/camera/og-menu/og4-data.h"
#include "../modules/camera/og-menu/og4-order.h"
int main(void){
    unsigned char buf[END], saved[END]; unsigned j=0;
    for(unsigned i=0;i<sizeof packed;){
        unsigned b=packed[i++];
        if(b==255){unsigned n=packed[i++]; if(n){
            unsigned d=packed[i]+256u*packed[i+1]; i+=2;
            assert(d && d<=j && j+n<=END);
            while(n--){buf[j]=buf[j-d];j++;} continue;
        }}
        assert(j<END); buf[j++]=b;
    }
    assert(j==END); memcpy(saved,buf,END);
    assert(og4_order(buf+AP,LM-AP));
    const uint32_t expected[]={0x477,0x486,0x474,0x47a};
    memcpy(saved+AP+74+22,expected,16);
    assert(!memcmp(saved,buf,END));
    assert(!og4_order(buf+AP,LM-AP));
    assert(!og4_order(buf+AP,100));
    return 0;
}
