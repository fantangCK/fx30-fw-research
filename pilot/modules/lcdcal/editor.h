// SPDX-License-Identifier: GPL-3.0-only
// SPDX-FileCopyrightText: 2026 Himpq and Pilot contributors (https://github.com/Himpq/Pilot)
// Host-only FX30 editor. Uses the public transform and a replaceable mock panel,
// never the A6700 controller, CP addresses, event codes or brightness tables.
#pragma once
#include "transform.h"
typedef int (*LcdRead)(Calibration *);
typedef int (*LcdWrite)(const Calibration *);
typedef struct {
    Calibration base,last,confirmed;
    uint64_t paused_epoch;
    LcdRead read;
    LcdWrite write;
    int params[PARAMS],saved[PARAMS],active,blocked,comparing,applied;
} Editor;
static inline int lcd_begin(Editor *e,LcdRead read,LcdWrite write) {
    Calibration base;
    if(!e || e->active || e->blocked || e->paused_epoch || !read || !write) return 0;
    if(e->applied) {
        /* The current output is not a factory baseline. Keep the original
         * matrix/curves until a verified restore releases this context. */
        if(read!=e->read || write!=e->write) return 0;
        if(!read(&base) || memcmp(&base,&e->last,sizeof base)) { e->blocked=1; return 0; }
        memcpy(e->params,e->saved,sizeof e->params);
        e->active=1; e->comparing=0;
        return 1;
    }
    if(!read(&base) || !lcd_source_valid(&base)) return 0;
    *e=(Editor){.base=base,.last=base,.confirmed=base,.read=read,.write=write,.active=1};
    return 1;
}
static inline int lcd_matches(Editor *e,const Calibration *target) {
    Calibration check;
    return e->read(&check) && !memcmp(&check,target,sizeof check);
}
static inline int lcd_apply(Editor *e,const Calibration *target) {
    if(!e->active || e->blocked) return 0;
    if(!lcd_matches(e,&e->last)) { e->blocked=1; return 0; }
    if(!memcmp(target,&e->last,sizeof *target)) return 1;
    if(e->write(target) && lcd_matches(e,target)) { e->last=*target; return 1; }
    if(!lcd_matches(e,&e->base) && (!e->write(&e->base) || !lcd_matches(e,&e->base))) e->blocked=1;
    else e->last=e->base;
    return 0;
}
static inline int lcd_preview(Editor *e,int compare) {
    Calibration target=e->base;
    if(!compare && !lcd_convert(&e->base,e->params,&target)) return 0;
    if(!lcd_apply(e,&target)) return 0;
    e->comparing=!!compare;
    return 1;
}
static inline int lcd_end(Editor *e,int confirm) {
    if(!e || !e->active || e->blocked) return 0;
    if(confirm) {
        if(!lcd_preview(e,0)) return 0;
        e->confirmed=e->last;
        memcpy(e->saved,e->params,sizeof e->saved);
        e->applied=memcmp(&e->base,&e->confirmed,sizeof e->base)!=0;
    } else {
        if(!lcd_apply(e,&e->confirmed)) return 0;
        memcpy(e->params,e->saved,sizeof e->params);
    }
    e->active=e->comparing=0;
    return 1;
}
/* Before a known brightness, view or suspend transition, release the
 * current baseline. An unannounced change is foreign, not a new target. */
static inline int lcd_restore_stock(Editor *e) {
    if(!e || e->blocked) return 0;
    if(!e->active && !e->applied) { *e=(Editor){0}; return 1; }
    e->active=1;
    if(!lcd_apply(e,&e->base)) return 0;
    *e=(Editor){0};
    return 1;
}

/* Host simulation only. Release the old panel BEFORE a known transition.
 * Keep the confirmed parameters, never a draft or a transformed baseline. */
static inline int lcd_pause(Editor *e,uint64_t epoch) {
    if(!e || !epoch || e->blocked || e->paused_epoch) return 0;
    if(!e->applied) return lcd_restore_stock(e);
    Editor pending={.paused_epoch=epoch,.read=e->read,.write=e->write};
    memcpy(pending.saved,e->saved,sizeof pending.saved);
    if(!lcd_restore_stock(e)) return 0;
    *e=pending;
    return 1;
}
/* The caller must supply an independently verified stock baseline for this
 * epoch. A static curve hash or the HDMI-related extra field is insufficient.
 * A not-yet-ready panel may be checked again; a write attempt is one-shot. */
static inline int lcd_resume(Editor *e,uint64_t epoch,const Calibration *stock) {
    if(!e || !epoch || epoch!=e->paused_epoch || !stock || e->blocked) return 0;
    Editor next={0};
    if(!lcd_begin(&next,e->read,e->write) || memcmp(&next.base,stock,sizeof *stock)) return 0;
    memcpy(next.params,e->saved,sizeof next.params);
    if(!lcd_end(&next,1)) {
        *e=next.blocked?next:(Editor){0};
        return 0;
    }
    *e=next;
    return 1;
}
