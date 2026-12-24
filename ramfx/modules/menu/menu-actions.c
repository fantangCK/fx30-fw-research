#include "menu-actions.h"
#include <string.h>
#include <stddef.h>
/* Menu action dispatcher; feature work is delegated to module APIs. */
#ifdef RAMFX_OG_PROXY_EXPERIMENT
/* Commit Proxy-HD and, only when the readback verified the 1280 line,
 * report the resulting geometry. */
static const char *proxy_hd_commit(int report)
{
    int applied=0;
    const char *reason=ramfx_proxy_hd_sync(report,&applied);
    if (reason) return reason;
    return applied ? "OG ready: Proxy-HD 1920x1280" : NULL;
}
#endif
uint32_t confirm(void *ctrl, void *event)
{
    if (ctrl != list_owner || !our_group())
        return original_confirm(ctrl, event);
    if (list_closing)
        return 1;
    uint32_t slot = *confirm_row_id() - FIRST_GID;
    if (slot >= rows_at(cur_level)) {
        MENU_LOG("FX30_RAMFX_LIST CONFIRM ignored=stale-slot slot=%u level=%d\n",
                slot, cur_level);
        if (rows_at(cur_level)) {
            focus_row(ctrl, 0);
            force_repaint();
        }
        return 1;
    }
    const struct level_frame caller = capture_level(slot);
    const struct rowdef *r = &level_rows[cur_level][slot];
    MENU_LOG("FX30_RAMFX_LIST CONFIRM slot=%u level=%d action=%u value=%u\n",
            slot, cur_level, r->action, r->value);
#ifdef RAMFX_SENSOR_TRACE
    if (cur_level == LV_TRACE) {
        ramfx_trace_menu((int)slot, trace_labels);
        snapshot_labels();
        force_repaint();
        return 1;
    }
    if (ramfx_trace_busy() && r->action != ACT_OPEN && r->action != ACT_CANCEL) {
        record_notice(slot, "Trace running");
        return 1;
    }
#endif
    switch (r->action) {
    case ACT_INFO:
#ifdef RAMFX_SENSOR_LAB
        if (cur_level == LV_SENSOR) {
            if (slot < 2) capture_sensor(slot);
            snapshot_labels();
            force_repaint();
            return 1;
        }
#endif
        if (cur_level == LV_ADC14) {
#ifdef RAMFX_PARAMS_V5
            if (!slot) ramfx_param_snapshot(param_labels);
#ifdef RAMFX_PARAMS_V6
            else if (slot==4) ramfx_param_next(param_labels);
#endif
#endif
            snapshot_labels();
            force_repaint();
            return 1;
        }
#ifdef RAMFX_LOOK_CHECK
        if (cur_level == LV_DIAG && slot == 2) {
            snprintf(check_result, sizeof check_result, "%s", ramfx_check_looks());
            snapshot_labels();
            force_repaint();
            return 1;
        }
#endif
#ifdef RAMFX_DIAGNOSTICS
        if (cur_level==LV_DIAG && slot>=3) {
            const char *notice=slot==3 ? pb_toggle_trace() : NULL;
            snapshot_labels();
            if (notice) snprintf(action_text[3],sizeof(action_text[3]),"%s",notice);
            force_repaint();
        }
#endif
        return 1;
    case ACT_CANCEL:
        if (depth) restore_level(ctrl,"cancel");
        return 1;
    case ACT_FAN:
        finish_action(ctrl,slot,ramfx_fan_select(app_base,r->value));
        return 1;
    case ACT_ADC14:
        /* Show the synchronous probe result without leaving this level. */
        {
#ifdef RAMFX_ADC14_LAB
            if (r->value) {
                const uint32_t *mode = ((id_fn)(app_base+0x293c9e4u))();
                if (!mode || *mode != 0) {
                    snapshot_labels();
                    record_notice(slot, "Switch to Still");
                    return 1;
                }
            }
#endif
            const char *error = r->value==4 ? (ramfx_adc14_change(4)==1 ? NULL : "A000 patch rejected") : ramfx_adc14_select(r->value);
            snapshot_labels();
            if (r->value && error) record_notice(slot, error);
            force_repaint();
        }
        return 1;
    case ACT_RESET: {
        const char *reason=restore_video();
        if (!reason) reason=ramfx_fan_restore(app_base);
        if (!reason) reason=reset_look();
        /* Native photo preferences belong to the user. */
        finish_action(ctrl,slot,reason);
        return 1;
    }
    case ACT_REC_PICK:
        if ((ramfx_og_mode()!=RAMFX_OG_STOCK && ramfx_og_mode()!=-3) || ramfx_os_state()) {
            record_notice(slot,"Use Standard");
            return 1;
        }
        if (cur_level==LV_REC_RES) {
            unsigned resolution=rec_items[slot];
            unsigned format=ramfx_record_equivalent(rec_start.format,resolution);
            if (format) record_choose_format(ctrl, &caller, format);
            else {
                unsigned items[SLOT_COUNT];
                unsigned count = ramfx_record_formats(resolution, items);
                if (!count) record_notice(slot, "No supported codec");
                else {
                    memcpy(rec_items, items, count * sizeof(items[0]));
                    rec_count = count;
                    open_level(ctrl, &caller, LV_REC_CODEC, "choose-explicit-codec");
                }
            }
        } else if (cur_level==LV_REC_CODEC)
            record_choose_format(ctrl, &caller, rec_items[slot]);
        else
            record_commit(ctrl, slot, rec_next_format, rec_items[slot]);
        return 1;
    case ACT_OPEN:
        if (r->value==LV_REC_RES || r->value==LV_REC_CODEC || r->value==LV_REC_RATE) {
            if ((ramfx_og_mode()!=RAMFX_OG_STOCK && ramfx_og_mode()!=-3) || ramfx_os_state()) {
                record_notice(slot,"Use Standard");
                return 1;
            }
            if (!ramfx_record_read(app_base,&rec_start)) {
                record_notice(slot,"Recording settings unavailable");
                return 1;
            }
            rec_next_format=rec_start.format;
            if (r->value==LV_REC_RES) {
                rec_items[0]=0; rec_items[1]=1; rec_items[2]=2; rec_count=3;
            } else if (r->value==LV_REC_CODEC) {
                rec_count=ramfx_record_formats(ramfx_record_resolution(rec_start.format),rec_items);
            } else {
                rec_count=ramfx_record_rates(rec_start.format,rec_start.region,rec_items);
            }
            if (!rec_count) { record_notice(slot,"No supported choices"); return 1; }
        }
        if (r->value == LV_QUALITY) {
            quality_profile = ramfx_quality_current(app_base);
            if (!quality_profile) {
                snprintf(action_text[slot], sizeof(action_text[slot]), "%s", "Unavailable");
                force_repaint();
                return 1;
            }
        }
        open_level(ctrl, &caller, r->value, "open");
        return 1;
    case ACT_LOOK:
#ifdef RAMFX_LOOK_TONE
        strcpy(check_result,"Check Looks");
#endif
        finish_action(ctrl,slot,
#ifndef RAMFX_LOOK_RECOVERY
                      ramfx_cl_current()==r->value ||
#endif
                      !ramfx_cl_select(r->value)
                      ? NULL : ramfx_cl_current()<0 ? "Restart Required" : "Look Failed");
        return 1;
    case ACT_OG_MODE:
    case ACT_OS_MODE: {
        int og=ramfx_og_mode(), os=ramfx_os_state();
        if (!slot) {
            finish_action(ctrl,slot,restore_video());
            return 1;
        }
#if defined(RAMFX_QEMU_PLAYBACK) && defined(RAMFX_PB_EXACT)
        if (slot==1 || slot==2) {
            if (mode_slot(og,os)==(int)slot && playback_matches(slot==2)) {
                /* Movie is established: this click is the Proxy-HD commit
                 * point, and it is retried on every later click. */
                const char *proxy=NULL;
#ifdef RAMFX_OG_PROXY_EXPERIMENT
                proxy=proxy_hd_commit(1);
#endif
                finish_action(ctrl,slot,proxy);
                return 1;
            }
            snprintf(action_text[slot],sizeof(action_text[slot]),"Preparing...");
            force_repaint();
            const char *problem=select_pair(slot==2);
            finish_action(ctrl,slot,problem);
            if (!problem) {
                snprintf(action_text[0],sizeof(action_text[0]),"Switch to Movie");
                force_repaint();
            }
            return 1;
        }
#endif
        if (og==-3 && slot==(ramfx_og57_selected()?2u:1u)) {
            snprintf(action_text[slot],sizeof(action_text[slot]),"Switch to Movie");
            force_repaint();
            return 1;
        }
        if (mode_slot(og,os)==(int)slot) {
            const char *proxy=NULL;
#ifdef RAMFX_OG_PROXY_EXPERIMENT
            proxy=proxy_hd_commit(1);
#endif
            finish_action(ctrl,slot,proxy);
            return 1;
        }
        struct ramfx_record_state live;
        const char *reason=NULL;
#ifdef RAMFX_OG_PROXY_EXPERIMENT
        /* Proxy is optional.  Read it before OG so an enabled Proxy is carried
         * into the OG transaction; an unreadable state counts as OFF instead of
         * blocking the OG menu (no Proxy toggle required). */
        int proxy_state=ramfx_proxy_hd_state(app_base);
        if (proxy_state < 0) proxy_state=0;
#endif
        if (!reason) reason=mode_block(slot,og,os,ramfx_record_read(app_base,&live)?&live:NULL);
#ifdef RAMFX_QEMU_PLAYBACK
        if (!reason && (playback_uncertain || playback_state>0)) reason="Restore Standard";
#endif
        if (!reason) {
            if (slot==3) reason=ramfx_os_select_current(app_base,1);
            else reason=ramfx_og_select_profile(app_base,slot==2 ? RAMFX_OG_57K :
                                               slot ? RAMFX_OG_S4K : RAMFX_OG_STOCK);
#ifdef RAMFX_OG_PROXY_EXPERIMENT
            /* 4K OG and 5.7K OG both use the Proxy-HD experiment.  The profile
             * is only prepared here: while the Movie pipeline is not up yet the
             * commit defers to the next 4K OG+PB / 5.7K click in Movie. */
            if ((slot==1 || slot==2) && proxy_state > 0) {
                const char *proxy=ramfx_proxy_hd_sync(0,NULL);
                if (proxy) {
                    /* Never leave an OG profile half-applied after a proxy
                     * transaction failure. */
                    (void)restore_video();
                    reason=proxy;
                }
            }
#endif
        }
        if (reason && !strcmp(reason,"OG ready: switch to Movie")) {
            snapshot_labels();

            snprintf(action_text[slot],sizeof(action_text[slot]),"Switch to Movie");
            force_repaint();
        } else finish_action(ctrl,slot,reason);
        return 1;
    }
    case ACT_QUALITY:
        finish_action(ctrl,slot,ramfx_quality_apply(app_base,quality_profile,r->value));
        return 1;
    case ACT_RAW: {
        int raw_ok = ramfx_raw_available(app_base) &&
            (ramfx_raw_selected(app_base,r->value) || ramfx_raw_select(app_base,r->value));
        if (raw_ok) raw_ok = sync_raw_adc(0);
        finish_action(ctrl,slot,raw_ok ? NULL : "RAW/ADC14 Unavailable");
        return 1;
    }
    case ACT_BURST:
        finish_action(ctrl,slot,ramfx_burst_available(app_base) &&
            (ramfx_burst_selected(app_base,r->value) || ramfx_burst_select(app_base,r->value))
            ? NULL : "Drive Unavailable");
        return 1;
    }
    return 1;
}



