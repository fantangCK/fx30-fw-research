// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "pilot.h"
#include "calibration_data.h"
#include <string.h>

/* FX30 6.01 only. Identity anchors for the default gather, dispatch and
 * output-1 callbacks. This is not a full firmware integrity check. */
static const struct { uint32_t va,words[4]; } lcd_signatures[]={
#ifdef PILOT_LCDCAL_LIVE_LAB
    {0xb0f2dc,{0x28030024,0x4620d002,0xfee2f01d,0x2c053401}},
    {0xb2d0c4,{0x0fc0f855,0xd10f2801,0xf5ce4620,0x2000f0af}},
    {0xb2d0e0,{0xf746f5cd,0xf0004620,0x602efb11,0xbb04f85d}},
    {0xb2d098,{0x3220f24a,0xf2c023c4,0xfb0012d9,0xf8c02003}},
    {0xb2d1f4,{0x21014620,0xbb04f85d,0x40f0e8bd,0xbf4af7ff}},
#endif
    {0x4fb230,{0xaf03b5f0,0x0b00e92d,0xf24ab0da,0x46043820}},
    {0x4fb2f8,{0xf21f4621,0xa84ff64b,0xf2204621,0xa805f276}},
    {0x4fb300,{0xf2204621,0xa805f276,0xf2204621,0x2c03f78d}},
    {0x4fba98,{0x4649a855,0xf1d1f236,0x4649a84f,0xf5f5f235}},
    {0x4fbaa0,{0x4649a84f,0xf5f5f235,0x4649a805,0xf249f236}},
    {0x1102e8c,{0xb0a775,0xb0a787,0xb0a799,0xb0a7ab}},
    {0x1102f30,{0xb0aa5b,0xb0aa6d,0xb0aa7f,0xb0aa91}},
    {0x1102f74,{0xb0ab8d,0xb0ac15,0xb0ac53,0xb0ac91}}
};
typedef PilotStatus (*LcdReadCp)(uint64_t,void *,size_t);
/* No device pointers, MMIO or transport for writes. Compare the entire
 * aligned source span, including the auxiliary area and curve padding. */
typedef struct {
    uint32_t output[5],desc[4],stage[2],pending;
    uint8_t gate[4],event[4],flags[16],enable[4],raw[0x198];
} LcdSample;
static inline int lcd_sample_pending(LcdReadCp read_cp,LcdSample *s,unsigned max_pending)
{
    const uint32_t expected[]={1,3,3,3,3},active[]={48,48,1,1};
    uint32_t after[2];
    const uint32_t src=0x1d69ee8;
#define LCD_READ(a,b) (read_cp((a),&(b),sizeof(b))==PILOT_STATUS_OK)
    return LCD_READ(0x15862d0,s->output) && !memcmp(s->output,expected,sizeof expected) &&
           LCD_READ(0x1d69b78,s->desc) && !memcmp(s->desc,active,sizeof active) &&
           LCD_READ(0x1d9a344,s->stage) && s->stage[0]==100 && !s->stage[1] &&
           LCD_READ(0x16160b4,s->gate) && LCD_READ(0x1616254,s->event) &&
           !(s->gate[2] && s->event[0]==17) && LCD_READ(0x1d9a3e0,s->pending) && s->pending<=max_pending &&
           LCD_READ(src+0x82ac,s->flags) && s->flags[0]==1 && s->flags[1]==1 && !s->flags[13] &&
           LCD_READ(src+0x53e4,s->enable) && s->enable[2]==1 && LCD_READ(src+0x54d4,s->raw) &&
           LCD_READ(0x1d9a344,after) && !memcmp(s->stage,after,sizeof after);
#undef LCD_READ
}
static inline int lcd_sample(LcdReadCp read_cp,LcdSample *s)
{
    return lcd_sample_pending(read_cp,s,0);
}
static inline int lcd_snapshot(LcdReadCp read_cp,Calibration *out,LcdSample *snapshot)
{
    if(!read_cp || !out) return 0;
    for(size_t i=0;i<sizeof lcd_signatures/sizeof *lcd_signatures;i++) {
        uint32_t words[4];
        if(read_cp(lcd_signatures[i].va,words,sizeof words)!=PILOT_STATUS_OK ||
           memcmp(words,lcd_signatures[i].words,sizeof words)) return 0;
    }
    LcdSample a,b;
    if(!lcd_sample(read_cp,&a) || !lcd_sample(read_cp,&b) || memcmp(&a,&b,sizeof a)) return 0;
    Calibration base;
    memcpy(base.matrix,a.raw,sizeof base.matrix);
    for(int c=0;c<3;c++) memcpy(base.curve[c],a.raw+0x56+c*0x70,sizeof base.curve[c]);
    if(!lcd_source_valid(&base)) return 0;
    if(snapshot) *snapshot=a;
    *out=base;
    return 1;
}
static inline int lcd_read_source(LcdReadCp read_cp,Calibration *out)
{
    return lcd_snapshot(read_cp,out,NULL);
}
