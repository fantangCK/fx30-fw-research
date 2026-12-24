#include "menu-recording.h"
#include "menu-feature-runtime.h"
extern int ramfx_og57_selected(void);
extern const char *ramfx_og4_issue(void);
#ifdef RAMFX_OG_PROXY_EXPERIMENT
extern int ramfx_og_proxy_cp(int op);
const char *ramfx_proxy_hd_set(int apply)
{
    int rc=-1;
    /* CP may still be settling immediately after OG profile construction. */
    for (unsigned attempt=0; attempt<5; ++attempt) {
        rc=ramfx_og_proxy_cp(apply ? 1 : 0);
        if (!rc) return NULL;
        if (rc == -2) break;
    }
    if (rc == -2) return apply ? "PXY-GUARD" : "PXY-RESTORE";
    return apply ? "PXY-RETRY" : "PXY-UNDO";
}
int ramfx_proxy_hd_state(uintptr_t base)
{
    typedef unsigned (*get_fn)(void);
    if (!base) return -1;
    /* Prefer the native getter; the pointer cell is only a fallback. */
    unsigned v=((get_fn)(base+0x1de976cu))();
    if (v==0u || v==1u) return (int)v;
    typedef const volatile unsigned *(*cell_fn)(void);
    const volatile unsigned *cell=((cell_fn)(base+0x2935738u))();
    return cell ? (*cell ? 1 : 0) : -1;
}
const char *ramfx_proxy_hd_check(uintptr_t base)
{
    return ramfx_proxy_hd_state(base) < 0 ? "Proxy state unavailable" : NULL;
}
/* Commit the Proxy-HD geometry only once the Movie pipeline owns the CP size
 * line (OG mode already 4K/5.7K).  Right after the profile is prepared the
 * request is deferred: nothing is written and nothing is reported as done.
 * Returns NULL when Proxy is off, deferred, or applied (`*applied` = 1 only
 * after the whole 64B line was read back at 1920x1280); fatal reasons else. */
const char *ramfx_proxy_hd_sync(int report, int *applied)
{
    if (applied) *applied = 0;
    int state=ramfx_proxy_hd_state(app_base);
    if (state < 0) state=0;   /* unreadable Proxy counts as OFF, never blocks OG */
    if (!state) return NULL;
    int og=ramfx_og_mode();
    if (og != RAMFX_OG_S4K && og != RAMFX_OG_57K) return NULL;
    int rc=-1;
    for (unsigned attempt=0; attempt<5; ++attempt) {
        rc=ramfx_og_proxy_cp(1);
        if (!rc || rc == -2) break;
    }
    if (!rc) { if (applied) *applied=1; return NULL; }
    if (rc == -2) return "PXY-GUARD";
    return report ? "PXY-RETRY" : NULL;
}
#endif
#include <string.h>
#include <unistd.h>
/* recording action helpers; included by native-menu.c to preserve the current ABI build. */
void record_notice(unsigned slot,const char *reason)
{
    MENU_LOG("RAMFX R8: %s\n",reason);
    /* "OG ready:" lines are status, not failures: show them verbatim. */
    if (!strncmp(reason,"OG ready:",9)) {
    } else if (strstr(reason,"cold boot") || strstr(reason,"Cold boot")) reason="Restart Required";
    else if ((strstr(reason,"proxy") || strstr(reason,"Proxy")) && strncmp(reason,"OG: ",4)) reason="Check Proxy";
    else if (strstr(reason,"Still")) reason="Switch to Still";
    else if (strstr(reason,"Movie")) reason="Switch to Movie";
    else {
        unsigned spaces=0;
        for (const char *c=reason; *c; ++c) spaces+=*c==' ';
        if (spaces>2 || strlen(reason)>29) reason="Check Settings";
    }
#ifdef RAMFX_DIAGNOSTICS
    snprintf(last_error,sizeof(last_error),"%.29s",reason);
#endif
    snprintf(action_text[slot],sizeof(action_text[slot]),"%.29s",reason);
    force_repaint();
}

void finish_action(void *ctrl, unsigned slot, const char *reason)
{
    if (reason) { snapshot_labels(); record_notice(slot,reason); }
    else if (depth) restore_level(ctrl,"applied");
    else { snapshot_labels(); force_repaint(); }
}

void record_commit(void *ctrl, unsigned slot, unsigned format, unsigned rate)
{
    const char *reason=ramfx_record_apply(app_base,&rec_start,format,rate);
    if (reason) record_notice(slot,reason);
    else {
        while (depth && history[depth - 1].level != LV_REC)
            --depth;
        if (depth)
            restore_level(ctrl, "record-set");
    }
}

void record_choose_format(void *ctrl, const struct level_frame *caller, unsigned format)
{
    if (ramfx_record_rate_ok(format,rec_start.region,rec_start.rate)) {
        record_commit(ctrl, caller->slot, format, rec_start.rate);
        return;
    }
    unsigned items[SLOT_COUNT];
    unsigned count = ramfx_record_rates(format, rec_start.region, items);
    if (!count) {
        record_notice(caller->slot, "No Frame Rate");
        return;
    }
    memcpy(rec_items, items, count * sizeof(items[0]));
    rec_count = count;
    rec_next_format = format;
    open_level(ctrl, caller, LV_REC_RATE, "choose-explicit-rate");
}

const char *reset_look(void)
{
    int current=ramfx_cl_current();
#ifndef RAMFX_LOOK_RECOVERY
    if (!current) return NULL;
#endif
    if (current<0) return "Restart Required";
    int rc=ramfx_cl_select(0);
    current=ramfx_cl_current();
    if (current<0) return "Restart Required";
    return rc || current ? "Look Restore Failed" : NULL;
}

const char *restore_video(void)
{
    /* Do not partially disable playback if the OG backend needs Still. */
    if (ramfx_og_active()) {
        const uint32_t *mode=((id_fn)(app_base+0x293c9e4u))();
        if (!mode || *mode!=0) return "Switch to Still";
    }
#ifdef RAMFX_QEMU_PLAYBACK
    if (playback_state>0 || playback_uncertain) {
        const char *reason=set_og_playback(0);
        if (reason) return reason;
    }
#endif
    const char *reason=NULL;
#ifdef RAMFX_OG_PROXY_EXPERIMENT
    /* Return the shared HD size entries before dropping the OG gate. */
    reason=ramfx_proxy_hd_set(0);
#endif
    if (!reason) reason=ramfx_og_select_profile(app_base,RAMFX_OG_STOCK);
    if (!reason && ramfx_os_state()) reason=ramfx_os_select_current(app_base,0);
    return reason;
}

#if defined(RAMFX_QEMU_PLAYBACK) && defined(RAMFX_PB_EXACT)
const char *prepare_pair(int is57)
{
    int proxy_state=0;
#ifdef RAMFX_OG_PROXY_EXPERIMENT
    proxy_state=ramfx_proxy_hd_state(app_base);
    if (proxy_state < 0) proxy_state=0;
#endif
    const char *reason=ramfx_og_select_profile(app_base,is57 ? RAMFX_OG_57K : RAMFX_OG_S4K);
    if (reason && strcmp(reason,"OG ready: switch to Movie")) return reason;
#ifdef RAMFX_OG_PROXY_EXPERIMENT
    /* Proxy is optional.  The Movie pipeline rebuilds the CP size line on
     * mode entry, so the commit is deferred until OG mode is established. */
    if (proxy_state) {
        const char *proxy=ramfx_proxy_hd_sync(0,NULL);
        if (proxy) return proxy;
    }
#else
    (void)reason;
#endif
    struct ramfx_record_state live;
    if (ramfx_og_mode()!=-3 || !!ramfx_og57_selected()!=is57 ||
        !ramfx_record_read(app_base,&live) || !playback_record_ok(&live,is57))
        return "Check Recording";
    return is57 ? NULL : set_og_playback(1);
}

const char *select_pair(int is57)
{
    int og=ramfx_og_mode();
    int previous=og==-3 ? !!ramfx_og57_selected() : -1;
    if (playback_uncertain || og==-2) return "Restart Required";
    if (og==-1) return ramfx_og4_issue();
    int proxy_state=ramfx_proxy_hd_state(app_base);
    /* Proxy is optional. A cold/native-uninitialised state must not block OG;
     * treat it as OFF until the native state becomes readable. */
    if (proxy_state < 0) proxy_state=0;
    if (previous==is57 && playback_matches(is57)) return NULL;
    if (og!=RAMFX_OG_STOCK && previous<0) return "Switch to Still";
    struct ramfx_record_state live;
#ifdef RAMFX_OG_MSC_TEST
    if (!is57 && og==RAMFX_OG_STOCK && !ramfx_os_state() && playback_state<=0 &&
        ramfx_record_read(app_base,&live) && live.format==7 && live.region==0 && live.rate==0) {
        extern int ramfx_refresh_sample(void);
        static char sample[32];
        int v=ramfx_refresh_sample();
        if (v<0) {
            switch(v){
            case -2:return "Stock R: DMA-failed";
            case -3:return "Stock R changed";
            case -4:return "Stock R: out-of-range";
            case -5:return "Stock F: DMA-failed";
            case -6:return "Stock F changed";
            case -7:return "Stock L: DMA-failed";
            case -8:return "Stock L changed";
            default:return "Stock session failed";
            }
        }
        snprintf(sample,sizeof sample,"Stock R%u/F%02X/N%u/V%u/L%u",
                 ((unsigned)v>>8)&65535,(unsigned)v&255,((unsigned)v>>24)&3,
                 ((unsigned)v>>26)&3,((unsigned)v>>28)&3);
        return sample;
    }
#endif
    const char *reason=mode_block(is57?2:1,og,ramfx_os_state(),
                                  ramfx_record_read(app_base,&live)?&live:NULL);
    if (reason) return reason;
    if (previous>=0 && (reason=restore_video())) return reason;
    if (previous<0 && playback_state==1) {
        /* Disable a previously confirmed PB pair before changing profiles. */
        if ((reason=set_og_playback(0))) return reason;
    }
    reason=prepare_pair(is57);
    if (!reason) return NULL;
    MENU_LOG("RAMFX_PAIR failed: %s\n",reason);
    if (previous<0 && !ramfx_og_active() && !playback_uncertain && playback_state!=1) return reason;
    if (restore_video()) return "Restore Standard";
    if (previous>=0) {
        if (!prepare_pair(previous)) return "Previous Restored";
        if (restore_video()) return "Restart Required";
    }
    return "Standard Restored";
}
#endif



