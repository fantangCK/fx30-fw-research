#pragma once
#include <string.h>
#include "opd_curve.h"

/* Pure replay of Pilot Canvas 827b900 metering statistics (WB off).
 * The caller must supply a complete, stable grid, not an LCD image or a
 * physical address. Geometry is explicit; no FX30 layout is assumed. */
enum PilotMeterCurve { METER_709, METER_SLOG3 };
typedef struct {
    unsigned cols, rows;
    uint8_t profile[4][48];  /* R, G, B, Y; mean of four highest per column */
    uint16_t hist[3][32];    /* raw RGB counts, before display smoothing */
} PilotMeterScope;

static inline unsigned meter_word(const uint8_t *p)
{
    return p[0] | ((unsigned)p[1]<<8);
}

static inline int pilot_meter_scope(const uint8_t *raw,size_t bytes,
                                    unsigned cols,unsigned rows,
                                    enum PilotMeterCurve curve,PilotMeterScope *out)
{
    if(!raw || !out || !((cols==44 && (rows==32 || rows==30)) || (cols==48 && rows==26)) ||
       bytes!=cols*rows*8u || (curve!=METER_709 && curve!=METER_SLOG3)) return 0;
    const uint8_t *lut=curve==METER_709 ? meter_lut_rec709 : meter_lut_slog3;
    PilotMeterScope result={.cols=cols,.rows=rows};
    for(unsigned x=0;x<cols;x++) {
        unsigned top[4][4]={{0}};
        for(unsigned y=0;y<rows;y++) {
            const uint8_t *a=raw+8*cols*y+4*x, *b=a+4*cols;
            unsigned r=meter_word(a), g1=meter_word(a+2), g2=meter_word(b), blue=meter_word(b+2);
            /* Only the measured FX30 44x30 profile admits a small signed
             * black pedestal. Do not accept arbitrary high-bit words. */
            if(rows==30) {
                int sr=(int16_t)r, sg1=(int16_t)g1, sg2=(int16_t)g2, sb=(int16_t)blue;
                r=(sr>=0 && sr<=4095)?(unsigned)sr:0;
                g1=(sg1>=0 && sg1<=4095)?(unsigned)sg1:0;
                g2=(sg2>=0 && sg2<=4095)?(unsigned)sg2:0;
                blue=(sb>=0 && sb<=4095)?(unsigned)sb:0;
            }
            /* Reject unknown layouts/trailers instead of inventing black cells. */
            if((r|g1|g2|blue)>4095) return 0;
            unsigned rgb[4]={meter_encode12(r*7/4,lut),meter_encode12(((g1+g2)/2)*7/4,lut),
                             meter_encode12(blue*7/4,lut),0};
            rgb[3]=(54*rgb[0]+183*rgb[1]+19*rgb[2])/256;
            for(unsigned c=0;c<4;c++) {
                unsigned v=rgb[c];
                if(c<3) result.hist[c][v>>3]++;
                for(unsigned i=0;i<4;i++) if(v>top[c][i]) {
                    unsigned prev=top[c][i]; top[c][i]=v; v=prev;
                }
            }
        }
        for(unsigned c=0;c<4;c++) {
            const unsigned *t=top[c];
            result.profile[c][x]=(uint8_t)((t[0]+t[1]+t[2]+t[3]+2)/4);
        }
    }
    *out=result;
    return 1;
}
