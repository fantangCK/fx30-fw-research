#include "menu-recording.h"
#include "menu-feature-runtime.h"
#include "og4-playback.h"
extern int ramfx_og57_selected(void);
extern const char *ramfx_og4_issue(void);
#include <string.h>
/* recording action helpers; included by native-menu.c to preserve the current ABI build. */
void record_notice(unsigned slot,const char *reason)
{
    MENU_LOG("RAMFX R8: %s\n",reason);
    if (strstr(reason,"cold boot") || strstr(reason,"Cold boot")) reason="Restart Required";
    else if (strstr(reason,"proxy")) reason="Disable Proxy";
    else if (strstr(reason,"Still")) reason="Switch to Still";
    else if (strstr(reason,"Movie")) reason="Switch to Movie";
    else if (strncmp(reason,"OG",2)) {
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

#if defined(RAMFX_QEMU_PLAYBACK) && defined(RAMFX_PB_EXACT)
static const char *recover_playback(void)
{
    int owned=playback_state>0 || playback_uncertain;
    int live=ramfx_playback_peek();
    if (live==0) {
        playback_state=0;
        playback_uncertain=0;
        return NULL;
    }
    if (!owned && live<0) return NULL;
    if (live>0 && !set_og_playback(0)) return NULL;
    if (!ramfx_playback_normalize_stock()) {
        playback_state=0;
        playback_uncertain=0;
        return NULL;
    }
    playback_state=-1;
    playback_uncertain=1;
    return ramfx_og_playback_detail();
}
#endif

const char *restore_video(void)
{
    /* Do not partially disable playback if the OG backend needs Still. */
    if (ramfx_og_active()) {
        const uint32_t *mode=((id_fn)(app_base+0x293c9e4u))();
        if (!mode || *mode!=0) return "Switch to Still";
    }
    const char *playback_reason=NULL;
#ifdef RAMFX_QEMU_PLAYBACK
#ifdef RAMFX_PB_EXACT
    playback_reason=recover_playback();
#else
    if (playback_state>0 || playback_uncertain)
        playback_reason=set_og_playback(0);
#endif
#endif
    const char *reason=ramfx_og_select_profile(app_base,RAMFX_OG_STOCK);
    if (!reason && ramfx_os_state()) reason=ramfx_os_select_current(app_base,0);
    return reason ? reason : playback_reason;
}

#if defined(RAMFX_QEMU_PLAYBACK) && defined(RAMFX_PB_EXACT)
const char *prepare_pair(int is57)
{
    const char *reason=ramfx_og_select_profile(app_base,is57 ? RAMFX_OG_57K : RAMFX_OG_S4K);
    if (reason && strcmp(reason,"OG ready: switch to Movie")) return reason;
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


