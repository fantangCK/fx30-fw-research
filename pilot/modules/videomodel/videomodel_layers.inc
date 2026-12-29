/* ---------- layer driver: apply order, restore reverse ---------- */
static int layer_pass(int apply)
{
    static const struct { int bit; const char *name; } order[] = {
        {L_TABLES, "cp_tables"}, {L_RECS, "records"}, {L_OUTSZ, "output"},
        {L_AVCAM, "avcam"}, {L_LIBMPR, "libmpr"}, {L_LCD, "screen"},
    };
#ifdef PILOT_OG_QEMU_TEST
    if (g_qemu_puremem) {
        vlog(apply ? "qemu test: sensor/encoder layers skipped"
                   : "qemu test: sensor/encoder restore skipped");
        return 0;
    }
#endif
    const struct vm_patch *tables=profile57 ? OG57_CP : OG_CP_TABLES;
    const struct vm_patch *out=profile57 ? OG57_OUT : OG_OUTSZ;
    const struct vm_patch *guards=profile57 ? OG57_GUARDS : OG_OUTSZ_GUARDS;
    size_t nt=profile57 ? REC_LEN(OG57_CP) : REC_LEN(OG_CP_TABLES);
    size_t no=profile57 ? REC_LEN(OG57_OUT) : REC_LEN(OG_OUTSZ);
    size_t ng=profile57 ? REC_LEN(OG57_GUARDS) : REC_LEN(OG_OUTSZ_GUARDS);
    int count = g_screen ? 6 : 5;
    int done_idx[6], ndone = 0;
    for (int k = 0; k < count; k++) {
        int idx = apply ? k : count - 1 - k;
        int bit = order[idx].bit;
        int already = 0, rc = -99;
        switch (bit) {
        case L_TABLES: rc = cp_patch_set(tables, nt, apply, &already); break;
        case L_RECS:   rc = patch_records(apply, &already); break;
        case L_OUTSZ:
            if (apply || og4_probe) {
                /* guards describe the surrounding rows and must hold */
                uint8_t gb[16];
                for (size_t gi = 0; gi < ng; gi++) {
                    if (guards[gi].len>sizeof gb || cp_read(guards[gi].addr, gb, guards[gi].len) ||
                        memcmp(gb, guards[gi].stock, guards[gi].len)) { rc = -60; goto guarded; }
                }
            }
            rc = cp_patch_set(out, no, apply, &already);
            guarded: break;
        case L_AVCAM:  rc = patch_avcam(apply, &already); break;
        case L_LIBMPR: rc = patch_libmpr(apply, &already); break;
        case L_LCD: rc=lcd_layer(apply,&already); break;
        }
        if (og4_probe) {
            if (rc<0 || already) {
                vlogf(order[idx].name,rc<0 ? rc : -96);
                return rc<0 ? rc : -96;
            }
            continue;
        }
        if (rc == 0 || rc == 1) { if (!already) done_idx[ndone++] = idx; continue; }
        vlogf(order[idx].name, rc);
        if (!profile57 && rc==-93) og4_fault=1;
        /* roll back the layers this run completed, in reverse order */
        while (ndone > 0) {
            int ridx = done_idx[--ndone];
            int al = 0;
            int undo=-99;
            switch (order[ridx].bit) {
            case L_TABLES: undo=cp_patch_set(tables, nt, !apply, &al); break;
            case L_RECS:   undo=patch_records(!apply, &al); break;
            case L_OUTSZ:  undo=cp_patch_set(out, no, !apply, &al); break;
            case L_AVCAM:  undo=patch_avcam(!apply, &al); break;
            case L_LIBMPR: undo=patch_libmpr(!apply, &al); break;
            case L_LCD:    undo=cp_patch_set(OG_LCD, sizeof(OG_LCD) / sizeof(OG_LCD[0]), !apply, &al); break;
            }
            if (!profile57 && undo<0) {
                vlogf(order[ridx].name,undo);
                og4_fault=1;
            }
        }
        return rc;
    }
    return 0;
}

/* ---------- HD oversample ---------- */
/* All layers must be on the source side before changing the first one.
 * Re-check the complete destination before claiming success. */
static int check_og_source(int apply)
{
    og4_probe=1;
    int rc=layer_pass(apply);
    og4_probe=0;
    return rc;
}
static int og_layers(int apply)
{
    if (profile57) return layer_pass(apply);
    int rc=check_og_source(apply);
    if (rc) return rc;
    rc=layer_pass(apply);
    if (check_og_source(rc ? apply : !apply)) {
        og4_fault=1;
        vlog("4K layer verification failed; manual recovery required");
        return -93;
    }
    return rc;
}

/* ---------- Sony step boundary hooks ----------
 * These hooks do not simulate the dial and do not call an unverified step
 * constructor.  They only wrap Sony's own already-scheduled mode/format/rec
 * step run functions.  Before Sony re-enters Movie or re-opens the recorder,
 * an already-active 4K OG memory state is repaired idempotently if suspend or
 * warm boot reset only part of it.  A cold-boot saved preference is still not
 * replayed here: applying it requires the explicit pending-row choice. */
typedef uint64_t (*step_run_fn)(void *step);
static uint64_t hook_step_mode(void *step);
static uint64_t hook_step_format(void *step);
static uint64_t hook_step_rec(void *step);

static const uint8_t step_mode_prologue[16] = {
    0xfd,0x7b,0xb5,0xa9, 0x83,0x06,0x80,0x52,
    0xfd,0x03,0x00,0x91, 0xf5,0x5b,0x02,0xa9
};
static const uint8_t step_format_prologue[16] = {
    0xfd,0x7b,0xbc,0xa9, 0xa5,0x02,0x80,0x52,
    0xe3,0x03,0x05,0x2a, 0xfd,0x03,0x00,0x91
};
static const uint8_t step_rec_prologue[16] = {
    0xfd,0x7b,0xb9,0xa9, 0xfd,0x03,0x00,0x91,
    0xf3,0x53,0x01,0xa9, 0xf3,0x03,0x00,0xaa
};
struct step_hook {
    uint32_t slot, run;
    const uint8_t *prologue;
    step_run_fn *original;
    step_run_fn replacement;
    uintptr_t saved;
    int active;
};
static step_run_fn orig_step_mode, orig_step_format, orig_step_rec;
static struct step_hook step_hooks[] = {
    { FX_STEP_MODE_SLOT, FX_STEP_MODE_RUN, step_mode_prologue, &orig_step_mode, hook_step_mode, 0, 0 },
    { FX_STEP_FORMAT_SLOT, FX_STEP_FORMAT_RUN, step_format_prologue, &orig_step_format, hook_step_format, 0, 0 },
    { FX_STEP_REC_SLOT, FX_STEP_REC_RUN, step_rec_prologue, &orig_step_rec, hook_step_rec, 0, 0 },
};
static int step_hook_state; /* 0 not installed, 1 active, negative foreign/failed */

static int step_hooks_install_locked(void)
{
    if (step_hook_state) return step_hook_state > 0;
    if (!g_appfw) return 0;
    for (size_t i=0;i<REC_LEN(step_hooks);i++) {
        const struct step_hook *h=&step_hooks[i];
        uintptr_t fn=g_appfw+h->run, slot=g_appfw+h->slot;
        if (memcmp((const void *)fn,h->prologue,16) || !rec_equal(slot,fn,8)) {
            step_hook_state=-1;
            vlogf("Sony step hook preimage mismatch",(int)i);
            return 0;
        }
    }
    size_t done=0;
    for (size_t i=0;i<REC_LEN(step_hooks);i++) {
        struct step_hook *h=&step_hooks[i];
        uintptr_t slot=g_appfw+h->slot;
        memcpy(&h->saved,(const void *)slot,sizeof h->saved);
        *h->original=(step_run_fn)h->saved;
        if (write_ptr(slot,(uintptr_t)h->replacement)) {
            while (done) {
                struct step_hook *u=&step_hooks[--done];
                (void)write_ptr(g_appfw+u->slot,u->saved);
                u->active=0;
            }
            step_hook_state=-2;
            vlogf("Sony step hook install failed",(int)i);
            return 0;
        }
        h->active=1;
        done++;
    }
    step_hook_state=1;
    vlog("Sony step hooks active: mode/format/recorder boundaries");
    return 1;
}

/* Repair only an already-owned 4K OG state.  layer_pass(1) is idempotent per
 * layer: whole target layers are left alone, whole stock layers are written,
 * and mixed/foreign layers refuse before writing.  This is intentionally not
 * a background watchdog; it runs only at Sony's recorder/pipeline boundary. */
static int og4_boundary_repair(const char *why)
{
    if (g_mode!=VM_OG4K || profile57 || g_busy || og4_fault || native_pending) return 0;
    if (!check_og_source(0)) return 0;
    vlogf("4K boundary repair requested",why && why[0]=='m' ? 1 : 2);
    int rc=layer_pass(1);
    if (!rc && check_og_source(0)) {
        og4_fault=1;
        rc=-93;
    }
    vlogf(why,rc);
    return rc;
}

static void step_boundary(const char *why)
{
    if (step_hook_state!=1 || g_mode!=VM_OG4K || profile57 || g_busy || og4_fault) return;
    if (pthread_mutex_trylock(&g_state_lock)) {
        vlog("Sony step boundary busy; repair skipped");
        return;
    }
    (void)og4_boundary_repair(why);
    pthread_mutex_unlock(&g_state_lock);
}

static uint32_t step_mode_to(const void *step)
{
    uint32_t to=0;
    if (step) memcpy(&to,(const uint8_t *)step+FX_STEP_MODE_TO,sizeof to);
    return to;
}
static uint64_t hook_step_mode(void *step)
{
    if (step_mode_to(step)==3) step_boundary("mode-enter 4K boundary repair");
    return orig_step_mode(step);
}
static uint64_t hook_step_format(void *step)
{
    step_boundary("format-step 4K boundary repair");
    return orig_step_format(step);
}
static uint64_t hook_step_rec(void *step)
{
    step_boundary("recorder-step 4K boundary repair");
    return orig_step_rec(step);
}

static int hdos_apply(int apply)
{
    int already = 0;
    int rc = cp_patch_set(HDOS_SITES, 4, apply, &already);
    return rc < 0 ? rc : 0;
}

/* Resolve at activation, after all SD modules have registered. */
static int playback(int command)
{
    int (*fn)(int)=(int (*)(int))dlsym(RTLD_DEFAULT,"pilot_playback_v1");
    return fn ? fn(command) : -1;
}
/* cross-module state for pilot_recording-style consumers:
 * 0 stock, 1 OG4K, 2 HDOS; negative while a transition is busy. */
__attribute__((visibility("default")))
int pilot_videomodel_mode(void)
{
    int mode=g_mode;
    return og4_fault || g_busy || recovery57 || (mode==VM_STOCK && native_pending) ? -1 : mode;
}

/* Keep the legacy mode query for existing dlsym clients. */
__attribute__((visibility("default")))
int pilot_opengate_mode(void) { return pilot_videomodel_mode(); }

static int pb_set(int enabled)
{
    int target=enabled ? 2 : 0;
    return playback(target)==target ? 0 : -1;
}

/* ---------- mutually-exclusive state machine (through stock) ----------
 * g_state_lock must be held by the caller. */
static int os_native_ready(void);
/* FX30 6.01 Rec Frame Rate parent +0x70/+0xa8, verified against stock
 * and the pinned body TOML. This is a menu availability gate, not REC telemetry. */
static int og57_switch_ok(void)
{
    const volatile uint32_t *mode=fx_ptr(0x293c9e4)();
    if (!mode) return 0;
    if (*mode==0) return 1; /* preserve Still recovery */
#if PILOT_OG57_MOVIE_LAB
    if (*mode!=1 || recovery57 || !rec_movie_context()) return 0;
    unsigned fmt=fx_get(FX_FMT_GET)();
    if (fmt!=6 && fmt!=7 && fmt!=9) return 0;
    const struct bank *rate=rate_banks[fmt-6];
    unsigned show=fmt==6 ? 0x1de4760 : fmt==9 ? 0x1de4a00 : 0x1de4840;
    uintptr_t parent=g_appfw+rate->parent;
    /* Parent setter may be owned by our hook on exit. Do not invoke it. */
    if (!rec_equal(parent+0x70,g_appfw+show,8) ||
        !rec_equal(parent+0xa8,g_appfw+rate->inhibit,8)) return 0;
    unsigned visible=fx_get(show)()&255u;
    if (!visible) return 0;
    unsigned inhibited=fx_get(rate->inhibit)()&255u;
    return *mode==1 && og57_context(1,visible,inhibited,
            rec_movie_context() && fmt==fx_get(FX_FMT_GET)());
#else
    return 0;
#endif
}
static int pipeline_locked(int to)
{
    /* Playback protection remains mandatory in both entry modes. */
#if !PILOT_OG57_LAB
    if (to==VM_OG57) return -95;
#endif
    if (to == g_mode) return 0;
    if (to != VM_STOCK && g_mode != VM_STOCK) return -86;
    if (to==VM_OG57 || g_mode==VM_OG57) {
        if (!og_resolve_cells()) return -77;
        if (!og57_switch_ok()) return -88;
    }
    /* Never tear down an active mode before checking the destination. */
    if (to == VM_HDOS && !os_native_ready()) return -85;
    if (g_mode==VM_OG57) {
        recovery57=1;
        int rc=og_layers(0);
        if (!rc) rc=check_og_source(1);
        if (rc) return rc; /* retain playback protection until fully restored */
        if (enforcement_restore()) return -84;
        if (playback(57)!=0) return -89;
        recovery57=0;
        g_mode=VM_STOCK;
        profile57=0;
    } else if (g_mode == VM_OG4K) {
#ifdef PILOT_OG_QEMU_TEST
        if (!g_qemu_puremem)
#endif
        {
            /* RAMFX pairing: the playback fix comes off before the OG layers.
             * If it cannot be verified off, stay in the consistent OG+PB
             * state instead of stranding a half-disabled pair. */
            int check=check_og_source(0);
            if (check) { og4_fault=1; return check; }
            int prc = pb_set(0);
            if (prc) {
                og4_fault=1;
                vlogf("playback restore failed", prc);
                toast(prc == -1 ? "Check Playback and Display" : "Playback state mismatch");
                return -100 + prc;
            }
        }
        if (enforcement_restore()) { og4_fault=1; return -84; }
        int rc = og_layers(0);
        if (rc) {
            /* Only re-pair after a verified reversal. Unknown state stays off. */
            if (og4_fault || check_og_source(0) ||
                enforcement_apply() || pb_set(1)) og4_fault=1;
            return rc;
        }
        g_mode = VM_STOCK;
#if PILOT_OG_UNIFIED
        pal50_active=0;
        route4=ROUTE_BASE;
#endif
    } else if (g_mode == VM_HDOS) {
        int rc = hdos_apply(0);
        if (!rc) rc = grey_restore();
        if (rc) return rc;
        g_mode = VM_STOCK;
    }
    if (to==VM_OG57) {
        profile57=1;
        int rc=og_prepare_settings();
        if (!rc && !og57_switch_ok()) rc=-88;
#if PILOT_OG57_LCD_LAB
        if (!rc) rc=lcd57_preflight();
#endif
        /* Refuse a stale 300M, 4K, or mixed profile before taking ownership. */
        g_screen=PILOT_OG57_LCD_LAB;
        if (!rc) rc=check_og_source(1);
        if (!rc && playback(58)!=1) rc=-89;
        if (rc) { profile57=0; return rc; }
        vlogf("5.7K LCD 3:2 requested; playback blocked",g_screen);
        rc=enforcement_apply();
        if (rc && !enforcement_restore() && playback(57)==0) {
            profile57=0;
            return rc;
        }
        if (!rc) rc=og_layers(1);
        if (!rc) rc=check_og_source(0);
        if (rc) {
            /* Unknown partial writes: never release playback until an explicit
             * Standard restore has verified the complete stock pipeline. */
            recovery57=1;
            g_mode=VM_OG57;
            return -94;
        }
        g_mode=VM_OG57;
        return 0;
    }
    if (to == VM_OG4K) {
        profile57=0;
#ifdef PILOT_OG_QEMU_TEST
        int screen=g_qemu_puremem ? 1 : playback(-1);
#else
        int screen=playback(-1);
#endif
        if (screen<0) return -87;
        g_screen=screen;
        vlogf("4K LCD 3:2 requested",screen);
        int rc = og_prepare_settings();
        if (!rc) rc = og_layers(1);
        if (!rc) {
            rc = enforcement_apply();
            if (rc) {
                if (enforcement_restore()) og4_fault=1;
                int rrc = og_layers(0);
                if (rrc) { og4_fault=1; vlogf("enforcement rollback layers", rrc); }
            }
        }
#ifdef PILOT_OG_QEMU_TEST
        if (!rc && !g_qemu_puremem) {
#else
        if (!rc) {
#endif
            /* RAMFX pairing: 4K OG always pairs with the playback fix. If the
             * pair cannot be completed, the whole entry rolls back. */
            int prc = pb_set(1);
            if (prc) {
                vlogf("playback enable failed", prc);
                if (pb_set(0)) og4_fault=1;
                if (enforcement_restore()) og4_fault=1;
                int rrc = og_layers(0);
                if (rrc) { og4_fault=1; vlogf("playback rollback layers", rrc); }
                rc = prc == -2 ? -202 : -201;
            }
        }
        if (rc) {
            vlogf("og apply failed", rc);
            return rc;
        }
        g_mode = VM_OG4K;
        return 0;
    }
    if (to == VM_HDOS) {
        if (grey_apply(VM_HDOS)) return -84;
        int rc = hdos_apply(1);
        if (rc && grey_restore()) return -84;
        if (!rc) g_mode = VM_HDOS;
        return rc;
    }
    return 0;
}

/* Do not run native setters with the OG hooks or HD grey rows installed. */
enum og_verdict { OG_WAIT, OG_CONFIRMED, OG_UNCHANGED, OG_INVALID };
struct og_tracker { struct rec_state last; unsigned samples; };
static struct og_tracker og_track;
static unsigned og_failures,og_paused;
static int transition_locked(int to)
{
    if (og4_fault) return -45;
    if ((g_mode==VM_STOCK && to==VM_OG4K) || to==VM_OG57) {
        og_track.samples=0; og_failures=0; og_paused=0;
    }
#if PILOT_OG50_LAB
    if (pal50_fault) return -45;
#endif
    if (g_mode==VM_STOCK && native_pending && to!=VM_STOCK) return -92;
    int rc=0;
    struct rec_state target={0};
    int entering4=g_mode==VM_STOCK && to==VM_OG4K;
    int direct57=to==VM_OG57 && g_mode==VM_OG4K;
    /* A user can move from 4K OG to 5.7K without a separate menu round-trip.
     * Tear down the complete 4K pair first, restore the saved Sony tuple, then
     * prepare the 5.7K-native tuple.  This is one foreground transaction; the
     * monitor never calls this handoff path. */
    if (direct57) {
        rc=pipeline_locked(VM_STOCK);
        if (!rc && native_pending) rc=native_restore();
        if (rc) {
            vlogf("4K to 5.7K handoff failed",rc);
            return rc;
        }
        vlog("4K to 5.7K handoff reached Standard");
    }
    if (!rc && to==VM_OG57 && g_mode==VM_STOCK) {
        profile57=1;
        rc=native_prepare_57();
        if (rc) {
            profile57=0;
            vlogf("5.7K native prepare failed",rc);
            return rc;
        }
        profile57=0;
    }
    if (g_mode==VM_STOCK && (to==VM_OG4K || to==VM_HDOS)) {
        if (to==VM_OG4K) {
            int screen=playback(-1);
            if (screen<0) return -87;
#if PILOT_OG_UNIFIED
            /* Freeze one AV design before any native setter. A later bank
             * change may abort entry, never swap tables during restoration. */
            struct rec_state a,b;
            unsigned proxy=g_cell_proxy ? *g_cell_proxy : 2;
            if (proxy>1 || !rec_snapshot_proxy(&a,proxy) || !rec_snapshot_proxy(&b,proxy) ||
                !same_record(&a,&b) || *g_cell_proxy!=proxy) return -90;
#if PILOT_OG_HS100_LAB
            if (a.region==1 && a.fmt==6 && a.fps==1 && a.quality==FX_REC_100M422) {
                if (proxy!=1) return -72;
                vlog("HS100 LAB preflight PAL HS50 q16 422 10bit proxy=off");
            }
#endif
            if (hs50_color_risk(&a)) {
#if PILOT_OG_HS200_LAB
                if (og_route(a.region,a.fmt,a.fps,proxy)!=ROUTE_HS50) return -97;
                vlog("HS200 LAB preflight PAL HS50 q8 422 10bit proxy=off; color risk");
#else
                return -97;
#endif
            }
            route4=og_route(a.region,a.fmt,a.fps,proxy);
            pal50_active=proxy==1 && a.region==1;
#endif
#if !PILOT_OG50_LAB || PILOT_OG_UNIFIED
            /* Reject foreign layers before native_begin can change a Sony bank.
             * The older PAL50 experiment selects its table after native_begin. */
            g_screen=screen;
            rc=check_og_source(1);
            if (rc) return rc;
#endif
        }
        og_proxy=1;
#if PILOT_OG_PROXY_TEST
        if (to==VM_OG4K && g_cell_proxy && *g_cell_proxy==0) {
            /* No codec conversion or synthetic proxy dimensions. A preselected
             * tuple must already pass the regular 4K whitelist. */
            struct rec_state before;
            if (!rec_snapshot_proxy(&before,0) || !rec_snapshot_proxy(&target,0) ||
                !same_record(&before,&target) || *g_cell_proxy!=0 ||
                !og_rate(target.fmt,target.region,target.fps) ||
                !og_quality(rec_bank(&target,2),target.quality)) return -72;
            og_proxy=0;
            native_saved=before;
            vlog("4K retaining Sony Proxy ON; no proxy geometry change");
        } else
#endif
        {
            rc=native_begin(to);
            if (!rc && !rec_snapshot(&target)) rc=-91;
        }
        if (rc) vlogf("native prepare failed",rc);
        else {
            char line[140];
            snprintf(line,sizeof line,"Sony saved region=%u fmt=%u fps=%u q=%u; target fmt=%u fps=%u",
                     native_saved.region,native_saved.fmt,native_saved.fps,native_saved.quality,
                     target.fmt,target.fps);
            vlog(line);
        }
    }
    if (!rc) rc=pipeline_locked(to);
    if (!rc && entering4 && g_mode==VM_OG4K) native_commit_4k(&target);
    if (og4_fault) return -45;
    if (g_mode==VM_STOCK && native_pending) {
        /* Automatic monitor exits never replay native settings in the background. */
        if (!g_busy || grey_count || native_restore()) {
            vlog("pipeline stock; Sony restore pending: Movie > Standard");
            return -92;
        }
        vlog(native_keep_4k ? "Standard: kept compatible Sony format/rate/quality" :
                             "native format/rate/quality restored");
    }
    return rc;
}

static void vlog_state(const char *tag)
{
    if (!og_resolve_cells()) {
        vlogf(tag, -78);
        return;
    }
    char b[160];
    snprintf(b, sizeof(b),
             "%s mode=%d fmt=%u fps=%u rec25=%u rec24=%u proxy=%u region=%u expo=%u",
             tag, g_mode, *g_cell_fmt, *g_cell_fps, *g_cell_rec25, *g_cell_rec24,
             *g_cell_proxy, *g_cell_region, *g_cell_expo);
    vlog(b);
}

/* The Sony menu can commit a different bank after its setter returns. Only
 * adopt a tuple that is stable, allowed at entry and legal in that bank.
 * This worker confirms Sony settings, not the dimensions of a captured file. */
static enum og_verdict og_sample(struct og_tracker *t,const struct rec_state *s,
                                 unsigned region,unsigned codecs)
{
    if (!s) { t->samples=0; return OG_WAIT; }
    if ((s->fmt!=6 && s->fmt!=7 && s->fmt!=9) || !(codecs & (1u<<s->fmt)) || s->region!=region ||
        !route_matches(s->fmt,region,s->fps) || !og_rate(s->fmt,region,s->fps) || !og_quality(rec_bank(s,2),s->quality)) {
        t->samples=0;
        return OG_INVALID;
    }
    if (!t->samples || !same_record(&t->last,s)) {
        t->last=*s; t->samples=1; return OG_WAIT;
    }
    if (t->samples==2) return OG_UNCHANGED;
    t->samples=2;
    return OG_CONFIRMED;
}

static void og_report(const char *tag,const struct rec_state *s)
{
    char line[144];
    snprintf(line,sizeof line,"%s region=%u fmt=%u fps=%u quality=%u proxy=%u allowed=%x",
             tag,s->region,s->fmt,s->fps,s->quality,*g_cell_proxy,og_codecs);
    vlog(line);
}

/* valid_bank checks stock setter ownership, so rec_snapshot cannot be used
 * while our Sony menu hooks are active. Read the active 5.7K bank only. */
static int read_og57(struct rec_state *s)
{
    if (g_mode!=VM_OG57 || !profile57 || recovery57 || !rec_movie_context()) return 0;
    s->region=fx_region(); s->fmt=fx_get(FX_FMT_GET)();
    if (s->region!=native_saved.region || s->fmt>9 || !(og_codecs&(1u<<s->fmt))) return 0;
    s->fps=fx_get(rate_banks[s->fmt-6]->get)();
    if (!og_rate(s->fmt,s->region,s->fps)) return 0;
    const struct bank *q=rec_bank(s,2);
    if (!q) return 0;
    s->quality=fx_get(q->get)();
    return og57_quality(q,s->quality) && *g_cell_fmt==s->fmt && *g_cell_proxy==1;
}
static void monitor_og57_locked(void)
{
    struct rec_state s;
    if (!read_og57(&s)) { og_track.samples=0; return; }
    if (og_sample(&og_track,&s,native_saved.region,og_codecs)==OG_CONFIRMED) {
        og_fmt=s.fmt;
        og_report("5.7K Sony settings confirmed",&s);
        toast(og57_label(s.fmt,s.quality));
    }
}

static void monitor_enforce_locked(void)
{
    if (!og_resolve_cells()) return;
    if (*g_cell_expo==2u) {
        vlog_state("monitor sq-detected");
        int rc=transition_locked(VM_STOCK);
        vlogf("monitor sq rollback",rc);
        toast(rc== -92 ? "Exit S&Q, select Standard in Movie" : "Check Standard after S&Q");
        return;
    }
    const volatile uint32_t *movie=fx_ptr(0x293c9e4)();
    if (!movie || *movie!=1) {
        if (!og_paused) vlog("4K readback paused outside Movie");
        og_paused=1; og_track.samples=0; og_failures=0;
        return;
    }
    if (og_paused) vlog("Movie re-entry: checking 4K settings");
    og_paused=0;
    struct rec_state s={fx_region(),fx_get(FX_FMT_GET)(),UINT32_MAX,UINT32_MAX};
    if (s.fmt==6 || s.fmt==7 || s.fmt==9) {
        s.fps=fx_get(rate_banks[s.fmt-6]->get)();
        const struct bank *q=rec_bank(&s,2);
        if (q) s.quality=fx_get(q->get)();
    }
    /* A setter and its backing cell need not commit in the same tick. */
    if (s.fmt!=*g_cell_fmt || s.region!=fx_region() || *movie!=1) {
        og_track.samples=0; og_failures=0; return;
    }
    enum og_verdict v=og_sample(&og_track,&s,native_saved.region,
                               *g_cell_proxy==og_proxy ? og_codecs : 0);
    if (v==OG_INVALID) {
        if (!og_failures) og_report("4K incompatible",&s);
        if (++og_failures>=3) {
            og_report("4K rollback",&s);
            int rc=transition_locked(VM_STOCK);
            vlogf("monitor failure rollback",rc);
            toast(rc== -92 ? "Select Standard in Movie to restore" : "Check 4K mode and Sony settings");
            og_failures=0;
        }
        return;
    }
    og_failures=0;
    if (v==OG_CONFIRMED) {
        og_fmt=s.fmt;
        og_report("4K Sony settings confirmed",&s);
#if PILOT_OG_HS200_LAB
        if (hs50_color_risk(&s)) {
            vlog("HS200 LAB stable Sony readback; check color and clip manually");
            toast("HS 200M TEST: CHECK COLOR");
            return;
        }
#endif
        toast("4K settings OK; verify 3:2 on LCD");
    }
}

#ifdef PILOT_OG_QEMU_TEST
static int qemu_test_enabled(void)
{
    return getenv("PILOT_OG_QEMU_TEST") != NULL;
}

static void qemu_control_locked(void)
{
    if (!qemu_test_enabled()) return;
    if (access("/tmp/pilot-og-stock", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-stock");
        int rc = transition_locked(VM_STOCK);
        vlogf("qemu control stock", rc);
        vlog_state("qemu stock state");
    }
    if (access("/tmp/pilot-og-apply", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-apply");
        g_qemu_puremem = 1;
        int rc = transition_locked(VM_OG4K);
        vlogf("qemu control apply", rc);
        vlog_state("qemu apply state");
    }
    if (access("/tmp/pilot-og-apply-full", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-apply-full");
        g_qemu_puremem = 0;
        int rc = transition_locked(VM_OG4K);
        vlogf("qemu control apply-full", rc);
        vlog_state("qemu apply-full state");
    }
    if (access("/tmp/pilot-og-violate-fps", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-violate-fps");
        if (g_mode == VM_OG4K && og_resolve_cells()) {
            fx_set(FX_FPS_S4K_SET)(FX_RATE_30P);
            vlog_state("qemu fps violation injected");
        }
    }
    if (access("/tmp/pilot-og-violate-rec25", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-violate-rec25");
        if (g_mode == VM_OG4K && og_resolve_cells()) {
            fx_set(FX_REC_S4K25_SET)(FX_REC_100M422);
            vlog_state("qemu rec25 violation injected");
        }
    }
    if (access("/tmp/pilot-og-violate-rec24", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-violate-rec24");
        if (g_mode == VM_OG4K && og_resolve_cells()) {
            fx_set(FX_REC_S4K24_SET)(FX_REC_140M422);
            vlog_state("qemu rec24 violation injected");
        }
    }
    if (access("/tmp/pilot-og-violate-proxy", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-violate-proxy");
        if (g_mode == VM_OG4K && og_resolve_cells()) {
            fx_set(FX_PROXY_SET)(0u);
            vlog_state("qemu proxy violation injected");
        }
    }
    if (access("/tmp/pilot-og-violate-fmt", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-violate-fmt");
        if (g_mode == VM_OG4K && og_resolve_cells()) {
            fx_set(FX_FMT_SET)(0u);
            vlog_state("qemu fmt violation injected");
        }
    }
}
#endif

#if PILOT_OG_INTENT_LAB
static void boot_resume_locked(void);
#endif
static void *og_monitor_thread(void *arg)
{
    (void)arg;
    for (;;) {
        usleep(150000);
        pthread_mutex_lock(&g_state_lock);
#ifdef PILOT_OG_QEMU_TEST
        qemu_control_locked();
#endif
        if (!step_hook_state && og_resolve_cells()) (void)step_hooks_install_locked();
#if PILOT_OG_INTENT_LAB
        boot_resume_locked();
#endif
        if (!og4_fault && g_enforcer_enabled && g_mode==VM_OG4K) monitor_enforce_locked();
        if (!og4_fault && g_enforcer_enabled && g_mode==VM_OG57 && !g_busy && !recovery57)
            monitor_og57_locked();
        pthread_mutex_unlock(&g_state_lock);
    }
    return NULL;
}

