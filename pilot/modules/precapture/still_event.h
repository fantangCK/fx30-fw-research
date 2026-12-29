#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Diagnostic replay of a borrowed FX30 6.01 App32 copy BEFORE raw conversion.
 * Nothing here reads a queue, installs a callback or authorizes a capture.
 * One zero-initialized trace per serial stream. Reset on gaps/resume/mode change.
 * Return values label observed edges; never use them as a consume/pass decision. */
enum { FX_RAW_HALF=0x1f1, FX_RAW_FULL=0xa7,
       FX_HALF_DOWN=0xc0000, FX_HALF_UP=0xc0001,
       FX_FULL_DOWN=0xd0000, FX_FULL_UP=0x150007 };
typedef struct {
    uint64_t start_us,full_us,last_us,last_lead_us;
    uint32_t cycles,cancelled;
    enum { SH_IDLE, SH_HALF, SH_FULL, SH_RETURN } phase;
} FxShutterTrace;

static inline unsigned fx_shutter_observe(FxShutterTrace *t,uint32_t queue,uint32_t source,
                                           const void *copy,size_t size,uint64_t us)
{
    if(!t || queue!=0x5503e0 || source==0x830128) return 0;
    if(!copy || size!=32) { t->phase=SH_IDLE; return 0; }
    uint32_t w[8];
    memcpy(w,copy,sizeof w);
    if(w[0]!=FX_RAW_HALF && w[0]!=FX_RAW_FULL) return 0;
    /* from_type=1 is only a candidate, not proof of physical origin. The
     * final 3 bytes are padding; ex_info is not the current key level. */
    if(!us || us<t->last_us || w[1] || w[2]>1 || w[3]>1 || w[6]!=1 || (w[7]&255)) {
        t->phase=SH_IDLE;
        return 0;
    }
    t->last_us=us;
    if(t->phase!=SH_IDLE && us-t->start_us>30000000u) t->phase=SH_IDLE;
    if(w[5] || w[2]==w[3]) return 0;
    if(w[0]==FX_RAW_HALF) {
        if(w[2]) {
            if(t->phase!=SH_IDLE) return 0;
            t->start_us=us;
            t->phase=SH_HALF;
            return FX_HALF_DOWN;
        }
        if(t->phase==SH_HALF) ++t->cancelled;
        else if(t->phase==SH_RETURN) {
            ++t->cycles;
            t->last_lead_us=t->full_us-t->start_us;
        } else { t->phase=SH_IDLE; return 0; }
        t->phase=SH_IDLE;
        return FX_HALF_UP;
    }
    if(w[2] && t->phase==SH_HALF) {
        t->full_us=us;
        t->phase=SH_FULL;
        return FX_FULL_DOWN;
    }
    if(!w[2] && t->phase==SH_FULL) {
        t->phase=SH_RETURN;
        return FX_FULL_UP;
    }
    if(!w[2] && t->phase==SH_HALF) t->phase=SH_IDLE; /* missed press */
    return 0;
}
