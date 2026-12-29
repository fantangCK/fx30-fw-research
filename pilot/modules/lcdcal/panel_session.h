// SPDX-License-Identifier: GPL-3.0-only
#pragma once
/* Host model of one serialized display service, NOT an AP/CP transport.
 * No firmware pointers: presenter/controller are image-relative type IDs.
 * epoch identifies the panel + stock brightness baseline, not the UI page.
 * Neither foreground nor output isolation can be inferred from registration. */
#include "editor.h"

enum LcdScene { LCD_NONE, LCD_LIVE, LCD_PHOTO };
typedef struct {
    uint64_t epoch;
    uint32_t sid, presenter, controller;
    int foreground, private_lcd;
} LcdFrame;

typedef struct {
    Editor editor;
    LcdDisplay display;
    LcdFrame frame;
    uint64_t deadline;
    uint32_t serial, acknowledged;
} LcdPanel;

static inline enum LcdScene lcd_scene(const LcdFrame *f)
{
    if(!f || !f->epoch || f->foreground!=1 || f->private_lcd!=1) return LCD_NONE;
    static const struct { uint32_t sid,p,c; enum LcdScene scene; } pairs[]={
        {0,   0x440D420,0x4589D28,LCD_LIVE},
        {0x20,0x440D300,0x45EF9B8,LCD_PHOTO},
        {0x23,0x440EBC0,0x45F1578,LCD_PHOTO},
        {0x25,0x440EB78,0x45F27F8,LCD_PHOTO}
    };
    for(unsigned i=0;i<sizeof pairs/sizeof *pairs;i++)
        if(f->sid==pairs[i].sid && f->presenter==pairs[i].p && f->controller==pairs[i].c)
            return pairs[i].scene;
    return LCD_NONE;
}

static inline int lcd_open(LcdPanel *s,const LcdFrame *f,enum LcdScene requested,
                           const Calibration *stock,LcdRead read,LcdWrite write)
{
    if(!s || requested==LCD_NONE || lcd_scene(f)!=requested || !lcd_source_valid(stock) ||
       s->editor.active || s->editor.blocked) return 0;
    Editor e={0};
    if(!lcd_begin(&e,read,write) || memcmp(&e.base,stock,sizeof e.base)) return 0;
    s->editor=e;
    s->frame=*f;
    s->deadline=0;
    s->acknowledged=0;
    s->display=(LcdDisplay){0};
    return 1;
}

/* The producer may have only one unacknowledged command. Keep the original
 * params separately so even plausible partial slot data can be rejected. */
static inline uint32_t lcd_stage(LcdPanel *s,const int *params,uint64_t deadline)
{
    if(!s || !params || !deadline || !s->editor.active || s->editor.blocked ||
       s->serial==UINT32_MAX || s->display.generation!=s->acknowledged) return 0;
    uint32_t seq=s->serial+1;
    if(!make_transform(params,&s->display.slot[seq&1].value)) return 0;
    memcpy(s->editor.params,params,sizeof s->editor.params);
    s->display.slot[seq&1].generation=seq;
    s->deadline=deadline;
    s->serial=s->display.generation=seq;
    return seq;
}

/* Call before brightness/sleep/route turnover. If ownership was already
 * lost, never restore an old brightness table into a different output. */
static inline int lcd_close(LcdPanel *s,const LcdFrame *f)
{
    if(!s || s->editor.blocked || !s->editor.active) return 0;
    Editor *e=&s->editor;
    s->display.generation=0;
    s->deadline=0;
    if(!f || f->private_lcd!=1 || f->epoch!=s->frame.epoch) {
        e->blocked=memcmp(&e->last,&e->base,sizeof e->base)!=0;
        e->active=0;
    } else if(!lcd_restore_stock(e)) e->blocked=1;
    s->display.receipt.status=e->blocked?LCD_MISMATCH:LCD_INACTIVE;
    return !e->blocked;
}

/* Recheck the current foreground independently at consumption time. A tick
 * with no new command can expire a preview but never reapply a stale one. */
static inline int lcd_present(LcdPanel *s,const LcdFrame *f,uint64_t now)
{
    if(!s || !s->editor.active || s->editor.blocked) return 0;
    LcdDisplay *d=&s->display;
    LcdReceipt *r=&d->receipt;
    ++r->events;
    uint32_t seq=d->generation;
    if(lcd_scene(f)==LCD_NONE || f->epoch!=s->frame.epoch || f->sid!=s->frame.sid ||
       !seq || now>=s->deadline) {
        lcd_close(s,f);
        return 0;
    }
    if(seq!=s->serial || r->generation!=s->acknowledged ||
       (s->acknowledged && r->status!=LCD_MATCH)) {
        if(lcd_close(s,f)) r->status=LCD_MISMATCH;
        return 0;
    }
    if(seq==s->acknowledged) {
        if(lcd_matches(&s->editor,&s->editor.last)) return 1;
        /* Another owner changed the panel after our last receipt. */
        s->editor.blocked=1;
        r->status=LCD_MISMATCH;
        return 0;
    }
    r->observed=seq;
    LcdTransform expected;
    Calibration target;
    const LcdTransform *t=&d->slot[seq&1].value;
    if(d->slot[seq&1].generation!=seq ||
       !make_transform(s->editor.params,&expected) || memcmp(t,&expected,sizeof expected) ||
       !lcd_transform_base(&s->editor.base,t,&target)) {
        if(lcd_close(s,f)) r->status=LCD_UNSUPPORTED;
        return 0;
    }
    if(!lcd_apply(&s->editor,&target)) {
        lcd_close(s,f);
        r->status=LCD_MISMATCH;
        return 0;
    }
    /* lcd_apply compared the entire readback, not just these two samples. */
    r->red=s->editor.last.matrix[0];
    r->mid=s->editor.last.curve[0][24];
    ++r->commits;
    r->status=LCD_MATCH;
    s->acknowledged=r->generation=seq;
    return 1;
}
