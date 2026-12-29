/* SPDX-License-Identifier: GPL-3.0-only
 * LCDCal derived from Himpq/Pilot cb931dc. See modules/nonvideo/NOTICE.md.
 * Host library: exports only pure byte-buffer transforms, no device APIs. */
#include "../modules/lcdcal/preview.h"
#include "../modules/lcdcal/reference.h"
#include "../modules/grid/profiles.h"
int fx_book(GridBook *book,int save) {
    if(save) book->check=grid_check(book);
    return grid_book_valid(book);
}
void fx_chart(uint8_t *rgb) {
    for(int i=0;i<24;i++) memcpy(rgb+3*i,patches[i],3);
}
int fx_preview(uint8_t *rgb,int w,int h,const int *params,const Grid *g) {
    LcdTransform t;
    if(!rgb || w<2 || h<2 || w>640 || h>480 || !make_transform(params,&t)) return 0;
    uint16_t *overlay=NULL;
    if(g) {
        overlay=calloc((size_t)w*h,sizeof *overlay);
        if(!overlay || !grid_paint((Surface){overlay,w,h},g)) { free(overlay); return 0; }
    }
    for(int i=0;i<w*h;i++,rgb+=3) {
        uint8_t src[3]; memcpy(src,rgb,3);
        int p=overlay?overlay[i]:0,alpha=p&15;
        for(int c=0;c<3;c++) {
            int base=lcd_channel(&t,src,c);
            rgb[c]=(base*(15-alpha)+((p>>(12-4*c))&15)*17*alpha+7)/15;
        }
    }
    free(overlay);
    return 1;
}

/* Reuse the production monitor, not the approximate photo histogram. */
#include "../modules/monitor/opd_panel.h"
int fx_scope(const uint8_t *grid,size_t bytes,int curve,int mode,uint8_t *out) {
    PilotMeterScope sample;
    uint16_t panel[PILOT_OPD_PIXELS];
    unsigned cols=bytes==48*26*8?48:44,rows=cols==48?26:bytes==44*32*8?32:30;
    if(!out || mode<OPD_LUMA || mode>OPD_HIST || !pilot_meter_scope(grid,bytes,cols,rows,curve,&sample)) return 0;
    opd_panel(&sample,mode,panel);
    for(unsigned i=0;i<PILOT_OPD_PIXELS;i++) for(int j=0;j<4;j++) *out++=((panel[i]>>(12-4*j))&15)*17;
    return 1;
}
