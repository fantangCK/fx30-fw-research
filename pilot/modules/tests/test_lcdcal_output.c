// SPDX-License-Identifier: GPL-3.0-only
/* Host regression and optional binary fixture producer for lcd_cp_replay.py. */
#include <assert.h>
#include <stdio.h>
#include "../lcdcal/transform.h"
#include "../lcdcal/fx30_output.h"
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static LcdCpStage stage(const Calibration *v) {
    LcdCpStage s;
    memset(&s,0xa5,sizeof s);
    memcpy(s.matrix,v->matrix,sizeof s.matrix);
    memcpy(s.curve,v->curve,sizeof s.curve);
    return s;
}

int main(int argc,char **argv) {
    Calibration base={.matrix={512,0,0,0,512,0,0,0,512}};
    for(int c=0;c<3;c++) for(int i=0;i<49;i++) base.curve[c][i]=1280*i/48;
    if(argc==2 && !strcmp(argv[1],"--fixture")) {
#ifdef _WIN32
        _setmode(_fileno(stdin),_O_BINARY);
        _setmode(_fileno(stdout),_O_BINARY);
#endif
        int8_t values[PARAMS]; int params[PARAMS]; Calibration target;
        if(fread(&base,1,sizeof base,stdin)!=sizeof base ||
           fread(values,1,sizeof values,stdin)!=sizeof values || getchar()!=EOF) return 2;
        for(int i=0;i<PARAMS;i++) params[i]=values[i];
        if(!lcd_convert(&base,params,&target)) return 3;
        return fwrite(&target,1,sizeof target,stdout)!=sizeof target;
    }
    assert(argc==1);
    LcdCpRoute route={7,11,LCD_CP_STILL,0,1,0,1,1,0,0};
    LcdCpPlan plan={.generation=7,.epoch=11,.scene=LCD_CP_STILL,.base=base};
    LcdCpStage original=stage(&base);
    memcpy(plan.aux,original.aux,sizeof plan.aux);
    for(int n=0;n<PARAMS;n++) for(int v=-7;v<=7;v+=7) {
        int params[PARAMS]={0}; params[n]=v;
        assert(lcd_convert(&base,params,&plan.target));
        LcdCpStage current=original, expected=stage(&plan.target);
        assert(lcd_cp_filter(&current,&plan,&route));
        assert(!memcmp(&current,&expected,sizeof current));
        if(v) assert(!lcd_cp_filter(&current,&plan,&route));
        assert(!memcmp(&current,&expected,sizeof current));
    }
    for(int i=0;i<10;i++) {
        LcdCpStage current=original;
        LcdCpRoute bad=route;
        uint32_t words[10]; memcpy(words,&bad,sizeof words); words[i]^=1;
        memcpy(&bad,words,sizeof bad);
        assert(!lcd_cp_filter(&current,&plan,&bad) && !memcmp(&current,&original,sizeof current));
    }
    route.scene=plan.scene=LCD_CP_PHOTO;
    LcdCpStage current=original;
    assert(lcd_cp_filter(&current,&plan,&route));
    current=original;
    for(int i=0;i<6;i++) {
        LcdCpPlan bad=plan;
        if(i==0) bad.target.curve[2][48]=1281;
        if(i==1) bad.target.matrix[8]=1024;
        if(i==2) bad.base.curve[2][47]--;
        if(i==3) bad.aux[11]++;
        if(i==4) bad.base.matrix[8]++;
        if(i==5) bad.scene=route.scene=3;
        assert(!lcd_cp_filter(&current,&bad,&route) && !memcmp(&current,&original,sizeof current));
    }
    puts("OK: FX30 transient output, stock/aux/route checks, no cumulative correction");
}
