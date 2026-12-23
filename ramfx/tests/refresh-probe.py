"""Exercise the MSC refresh probe against synthetic CP lines, without hardware."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / 'modules/camera/og-menu/og4-live.c').read_text()
probe = src[src.index('static int refresh_field('):src.index('int ramfx_refresh_sample(')]
code = r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8;
typedef uint32_t u32;
struct dma { unsigned phys; u8 *buf; };
static u8 buf[64];
static unsigned calls, fault, flip, lost;
static void barrier(void){}
static u32 word(u8 *p){u32 w; memcpy(&w,p,4);return w;}
static int transfer(unsigned write,u32 addr,unsigned phys,unsigned len){
    unsigned base[]={0x1571dc0,0x155d500,0x1615400};
    assert(!write && !phys && len==64 && calls<6 && addr==base[calls/2]);
    unsigned pos=64*(calls/2);
    if(++calls==fault)return 1;
    memset(buf,0,64);
    if(pos==128){buf[17]=lost&1;buf[18]=lost>>1;}
    if(!(calls%2) && flip>=pos && flip<pos+64)buf[flip-pos]^=1;
    return 0;
}
''' + probe + r'''
static int test(unsigned offset,unsigned error){
    struct dma d={0,buf};calls=0;flip=offset;fault=error;
    return refresh_sample(&d);
}
int main(void){
    assert(test(999,0)==0 && calls==6);
    assert(test(0,0)==1<<24);
    assert(test(0x28,0)==5<<24);
    assert(test(0x3c,0)==9<<24);
    assert(test(0x34,0)==-3 && test(64+47,0)==-6 && test(128+17,0)==-8);
    assert(test(999,1)==-2 && test(999,4)==-5 && test(999,6)==-7);
    for(lost=0;lost<4;lost++)assert(test(999,0)==(int)(lost<<28));
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'probe'
    subprocess.run(['cc','-x','c','-','-o',str(exe)],input=code,text=True,check=True)
    subprocess.run([str(exe)],check=True)
