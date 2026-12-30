// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stddef.h>
#include "calibration_data.h"

/* FX30 6.01: the transient area starting at SP+0x14 in the default
 * display path. This is not the padded CP profile (source stride 0x70). */
typedef struct {
    uint16_t curve[3][49], gap, aux[12], matrix[9];
} LcdCpStage;
_Static_assert(offsetof(LcdCpStage,aux)==0x13c-0x14,"auxiliary stage");
_Static_assert(offsetof(LcdCpStage,matrix)==0x154-0x14,"matrix stage");
_Static_assert(sizeof(LcdCpStage)==0x152,"do not touch trailing stack data");

enum { LCD_CP_STILL=1, LCD_CP_PHOTO=2 };
typedef struct {
    uint32_t generation, epoch, scene;
    Calibration base, target;
    uint16_t aux[12];
} LcdCpPlan;
/* Must be independently obtained at dispatch, NOT copied from the request.
 * Only fixtures currently supply this evidence. No live hook or transport. */
typedef struct {
    uint32_t generation, epoch, scene, channel, output, selector;
    uint32_t foreground, private_panel, hdmi, recording;
} LcdCpRoute;
_Static_assert(sizeof(LcdCpPlan)==660 && sizeof(LcdCpRoute)==40,"replay ABI");

/* Serialized immutable inputs only. Run on freshly materialized stock data;
 * a rejected adjustment leaves the entire original dispatch intact. */
static inline int lcd_cp_filter(LcdCpStage *s,const LcdCpPlan *p,const LcdCpRoute *r)
{
    if(!s || !p || !r || !r->generation || !r->epoch ||
       r->generation!=p->generation || r->epoch!=p->epoch || r->scene!=p->scene ||
       (r->scene!=LCD_CP_STILL && r->scene!=LCD_CP_PHOTO) ||
       r->channel || r->output!=1 || r->selector || r->foreground!=1 ||
       r->private_panel!=1 || r->hdmi || r->recording) return 0;
    if(!lcd_source_valid(&p->base) || !lcd_source_valid(&p->target)) return 0;
    for(int i=0;i<12;i++) if(s->aux[i]!=p->aux[i]) return 0;
    for(int i=0;i<9;i++) if(s->matrix[i]!=p->base.matrix[i]) return 0;
    for(int c=0;c<3;c++) {
        for(int i=0;i<49;i++) if(s->curve[c][i]!=p->base.curve[c][i]) return 0;
    }
    for(int i=0;i<9;i++) s->matrix[i]=p->target.matrix[i];
    for(int c=0;c<3;c++) for(int i=0;i<49;i++) s->curve[c][i]=p->target.curve[c][i];
    return 1; /* Prepared, not acknowledged by the physical display. */
}
