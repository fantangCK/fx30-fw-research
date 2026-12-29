#pragma once
#include <stdint.h>
#include "../common/rect.h"
/* Normalised events only; no body-specific key codes or native hooks. */
typedef struct { int x,y,down,drag; uint64_t at; } Touch;
enum { INPUT_PASS, INPUT_CAPTURE, INPUT_TAP, INPUT_HOLD, INPUT_DRAG, INPUT_DROP };
static inline int gesture(Touch *s,int phase,int x,int y,uint64_t now) {
    if(x<0 || y<0 || x>=640 || y>=480 || phase<0 || phase>2 || (s->down && now<s->at)) {
        s->down=0; return INPUT_PASS;
    }
    if(!phase) { *s=(Touch){x,y,1,0,now}; return INPUT_CAPTURE; }
    if(!s->down) return INPUT_PASS;
    int dx=x-s->x,dy=y-s->y;
    if(dx*dx+dy*dy>=64) s->drag=1;
    if(phase==1) return s->drag?INPUT_DRAG:INPUT_CAPTURE;
    s->down=0;
    return s->drag?INPUT_DROP:now-s->at>=500?INPUT_HOLD:INPUT_TAP;
}
typedef struct { uint64_t epoch; int dialog,editor,sigma,monitor,grid; } InputFocus;
enum { STOCK, EDITOR, SIGMA, MONITOR, GRID };
static inline int input_owner(InputFocus f,uint64_t generation,int safety) {
    if(!generation || generation!=f.epoch || safety || f.dialog) return STOCK;
    return f.editor?EDITOR:f.sigma?SIGMA:f.monitor?MONITOR:f.grid?GRID:STOCK;
}
