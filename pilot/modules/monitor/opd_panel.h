#pragma once
#include "monitor.h"
#include "opd_scope.h"

/* Canvas-style display processing only. Leave the replay statistics intact. */
enum { OPD_OFF, OPD_LUMA, OPD_PARADE, OPD_WAVE, OPD_HIST };
static inline void opd_smooth(unsigned *v,unsigned n)
{
    for(unsigned pass=0;pass<2;pass++) {
        unsigned left=v[0];
        for(unsigned i=0;i<n;i++) {
            unsigned mid=v[i],right=i+1<n ? v[i+1] : mid;
            v[i]=(left+2*mid+right+2)/4;
            left=mid;
        }
    }
}

/* Internal: only called with a decoded grid and validated panel. Interpolate
 * each trace across its plot and join steep edges. Additive channel masks
 * keep coincident RGB traces visible as white instead of last-writer blue. */
static inline void opd_panel(const PilotMeterScope *s,unsigned mode,uint16_t *panel)
{
    enum { W=PILOT_OPD_WIDTH, H=PILOT_OPD_HEIGHT, X=6, Y=6, PW=W-2*X, PH=H-2*Y };
    unsigned values[3][48];
    unsigned channels=mode==OPD_LUMA ? 1 : 3;
    unsigned n=mode==OPD_HIST ? 32 : s->cols;
    unsigned peak=mode==OPD_HIST ? 1 : 255;
    for(unsigned c=0;c<channels;c++) {
        for(unsigned i=0;i<n;i++)
            values[c][i]=mode==OPD_HIST ? s->hist[c][i] : s->profile[mode==OPD_LUMA ? 3 : c][i];
        opd_smooth(values[c],n);
        for(unsigned i=0;i<n;i++) if(values[c][i]>peak) peak=values[c][i];
    }
    for(unsigned y=0;y<H;y++) for(unsigned x=0;x<W;x++)
        panel[y*W+x]=(!x || !y || x==W-1 || y==H-1) ? 0x678d : 0x112b;
    unsigned width=mode==OPD_PARADE ? PW/3 : PW;
    for(unsigned x=0;x<PW;x++) {
        for(unsigned i=0;i<=4;i++) panel[(Y+i*(PH-1)/4)*W+X+x]=0x334c;
        if(x%width==0 || x%width==width-1)
            for(unsigned y=0;y<PH;y++) panel[(Y+y)*W+X+x]=0x445c;
    }
    for(unsigned c=0;c<channels;c++) {
        unsigned origin=X+(mode==OPD_PARADE ? c*width : 0);
        unsigned prev=0,span=width-1;
        unsigned color=channels==1 ? 0xfff0 : 0xf000>>(4*c);
        for(unsigned x=0;x<width;x++) {
            unsigned pos=x*(n-1),i=pos/span,f=pos%span;
            unsigned a=values[c][i],b=i+1<n ? values[c][i+1] : a;
            unsigned height=((span-f)*a+f*b)*(PH-1)/(span*peak);
            unsigned row=Y+PH-1-height;
            if(!x) prev=row;
            unsigned top=row<prev ? row : prev, bottom=row>prev ? row : prev;
            for(unsigned y=top;y<=bottom;y++) panel[y*W+origin+x]|=color|15;
            for(unsigned y=bottom+1;y<Y+PH;y++) panel[y*W+origin+x]|=color&0x4440;
            prev=row;
        }
    }
}
