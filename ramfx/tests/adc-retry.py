"""Host checks for bounded RAW ADC synchronization without a camera."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / 'modules/menu/menu-core.c').read_text()
start = src.index('int sync_raw_adc(')
end = src.index('\n}\n', start) + 3
fn = src[start:end]
assert 'ramfx_burst_' not in fn
code = r'''
#include <assert.h>
#define MENU_LOG(...) ((void)0)
static unsigned app_base, delays, calls, ready, changed;
static int results[3];
static void usleep(unsigned us){assert(us==250000 && ++delays<=2);}
static int ramfx_raw_available(unsigned b){(void)b;return delays>=ready;}
static unsigned ramfx_raw_adc_mode(unsigned b){(void)b;return changed && delays ? 3 : 4;}
static int ramfx_adc14_change(unsigned m){assert(m==4 && calls<3);return results[calls++];}
''' + fn + r'''
static void check(int loading,int a,int b,int c,int ok,unsigned tries,unsigned waits){
    delays=calls=0;results[0]=a;results[1]=b;results[2]=c;
    assert(sync_raw_adc(loading)==ok && calls==tries && delays==waits);
}
int main(void){
    check(1,1,0,0,1,1,0);
    check(1,-1,-2,1,1,3,2);
    check(1,-2,-2,-2,0,3,2);
    check(0,-2,1,1,0,1,0);
    for(int i=-7;i<=-3;i++)check(1,i,1,1,0,1,0);
    ready=1;check(1,1,0,0,1,1,1);
    ready=3;check(1,1,0,0,0,0,2);
    ready=0;changed=1;check(1,-2,1,1,0,1,1);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'retry'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-x', 'c', '-', '-o', str(exe)],
                   input=code, text=True, check=True)
    subprocess.run([str(exe)], check=True)
