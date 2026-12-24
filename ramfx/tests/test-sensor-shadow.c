/* Run with cpapp-b-stock.bin. Simulate loader columns in private memory. */
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "../modules/adc14.h"
#include "../modules/menu/diagnostics/sensor-shadow.h"
static unsigned char mem[0x440];
static int fault, calls;
static int read_mock(void *ctx,unsigned addr,unsigned char *out,unsigned n) {
    assert(ctx==mem && n==64 && !(addr&63) && addr>=0x1123dc0 && addr<=0x11241c0);
    memcpy(out, mem+addr-0x1123dc0,n);
    if (++calls==6 && fault==2) out[42]^=1;
    return fault!=1;
}
int main(int argc,char **argv) {
    assert(argc==2);
    FILE *f=fopen(argv[1],"rb"); assert(f);
    unsigned char v[7], row[20];
    assert(!fseek(f,0x1123dc0-0x108000,SEEK_SET));
    assert(fread(mem,1,sizeof mem,f)==sizeof mem);
    assert(sensor_shadow(mem,read_mock,v)==0);
    for (unsigned col=0;col<14;col++) {
        assert(!fseek(f,0x1038d1c-0x108000,SEEK_SET));
        for (int j=0;j<154;j++) {
            assert(fread(row,1,20,f)==20);
            unsigned addr; memcpy(&addr,row,4);
            if(addr>=0x1123dc0 && addr<0x1124200) mem[addr-0x1123dc0]=row[4+col];
        }
        assert(sensor_shadow(mem,read_mock,v)==(col==11||col==12?(int)col:0));
    }
    fclose(f);
    fault=1; assert(sensor_shadow(mem,read_mock,v)==-2);
    fault=2; calls=0; assert(sensor_shadow(mem,read_mock,v)==-4);
    fault=0; mem[40]^=1; assert(sensor_shadow(mem,read_mock,v)==-3);
    puts("14 stock columns, guard, unstable and failed read passed");
}
