"""Run the actual menu formatter and notice filter on the host."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / 'modules/menu/native-menu.c').read_text()
notice = src.split('static void record_notice(unsigned slot,const char *reason)',1)[1].split('static void finish_action',1)[0]
sample = src.split('static const char *select_pair',1)[1].split('extern int ramfx_refresh_sample(void);',1)[1].split('return sample;',1)[0]
code = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define MENU_LOG(...) ((void)0)
#define force_repaint() ((void)0)
static char action_text[1][32];
static int reading;
static int ramfx_refresh_sample(void){return reading;}
static void record_notice(unsigned slot,const char *reason)
""" + notice + 'static const char *format(void){' + sample + r"""
return sample;}
int main(void){
    int values[]={-1,-2,-3,-4,-5,-6,-7,-8,0,0x1000000,0x2000000,0x3fffffff};
    for(unsigned i=0;i<sizeof(values)/sizeof(*values);i++){
        reading=values[i];
        const char *msg=format();
        if(reading==0x3fffffff)assert(!strcmp(msg,"Stock R65535/FFF/N3/V3/L3"));
        record_notice(0,msg);
        assert(!strcmp(msg,action_text[0]));
        puts(action_text[0]);
    }
    record_notice(0,"one two three four");
    assert(!strcmp(action_text[0],"Check Settings"));
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'notice'
    subprocess.run(['cc','-x','c','-','-o',str(exe)],input=code,text=True,check=True)
    subprocess.run([str(exe)],check=True)
