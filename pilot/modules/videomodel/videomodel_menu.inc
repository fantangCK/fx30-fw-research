/* ---------- menu ---------- */
#ifndef PILOT_OG_INTENT_LAB
#define PILOT_OG_INTENT_LAB 0
#endif
static int video_route_fault(void)
{
#if PILOT_OG50_LAB
    return pal50_fault;
#else
    return 0;
#endif
}
#if PILOT_OG_INTENT_LAB
/* A preference, never evidence about the running pipeline. Match the entire
 * versioned record, including redundant mode bytes. No saved patch data. */
static _Atomic int saved_gate;
/* One record commits the remembered gate and its boot policy together.
 * Legacy OG1 records are manual only. Invalid records never arm a resume. */
enum { PREF_DISABLED, PREF_MANUAL, PREF_AUTO };
static int gate_policy=PREF_DISABLED;
static const char *const gate_records[][4]={
    [PREF_DISABLED]={[VM_STOCK]="OG0:DIS:DIS"},
    [PREF_MANUAL]={[VM_STOCK]="OG1:OFF:OFF",[VM_OG4K]="OG1:4KG:4KG",[VM_OG57]="OG1:57G:57G"},
    [PREF_AUTO]={[VM_STOCK]="OGA:A00:A00",[VM_OG4K]="OGA:A04:A04",[VM_OG57]="OGA:A57:A57"}
};
static int intent_load(int *policy)
{
    const PilotFileApi *f=g_api ? g_api->file : NULL;
    char buf[12]; size_t n=0;
    if (!f || f->struct_size<offsetof(PilotFileApi,read_bytes)+sizeof f->read_bytes ||
        !f->read_bytes || f->read_bytes(f,"og.pref",buf,sizeof buf,&n)!=PILOT_STATUS_OK || n!=11) return -1;
    for(int p=0;p<=PREF_AUTO;p++) for(int m=0;m<4;m++) {
        const char *rec=gate_records[p][m];
        if(rec && !memcmp(buf,rec,n)) { *policy=p; return m; }
    }
    return -1;
}
static int intent_read(void)
{
    gate_policy=PREF_DISABLED;
    int m=intent_load(&gate_policy);
    return m<0 ? VM_STOCK : m;
}
static int commit_intent(int policy,int mode)
{
    const PilotFileApi *f=g_api ? g_api->file : NULL;
    if(mode==VM_HDOS || policy==PREF_DISABLED) mode=VM_STOCK;
    if((unsigned)mode>=4 || (unsigned)policy>PREF_AUTO) return 0;
    const char *record=gate_records[policy][mode]; int actual=-1;
    if(!record || !f || f->struct_size<offsetof(PilotFileApi,write_bytes)+sizeof f->write_bytes ||
        !f->read_bytes || !f->write_bytes || f->write_bytes(f,"og.pref",record,11)!=PILOT_STATUS_OK ||
        intent_load(&actual)!=mode || actual!=policy) return 0;
    saved_gate=mode; gate_policy=policy;
    return 1;
}
static int intent_save(int mode) { return commit_intent(gate_policy,mode); }
/* One-shot boot resume.  The monitor may poll the state machine, but the write
 * itself happens at most once and only through the same native/pipeline
 * transaction as an explicit menu choice.  Absence of a safe context merely
 * leaves the state armed; a foreign/mixed layer, an active recovery state or a
 * failed transaction latches failure and leaves the manual pending row. */
static _Atomic int boot_resume_state; /* 0 idle, 1 armed, 2 done, negative failed/manual */
static void boot_resume_locked(void)
{
    if (boot_resume_state!=1) return;
    int want=saved_gate;
    if (want!=VM_OG4K && want!=VM_OG57) { boot_resume_state=0; return; }
    if (g_mode==want) { boot_resume_state=2; return; }
    if (g_mode!=VM_STOCK) { boot_resume_state=0; return; }
    if (step_hook_state<0 || native_pending || og4_fault || recovery57 || video_route_fault()) {
        boot_resume_state=-1;
        vlogf("boot OG resume blocked; use Apply saved",-1);
        return;
    }
    if (g_busy || step_hook_state!=1 || !og_resolve_cells()) return;
    const volatile uint32_t *dial=fx_ptr(0x293c9e4)();
    if (!dial || playback(-1)<0) return;
    if (want==VM_OG4K) {
        /* 4K entry owns a Sony recording-bank conversion, so Movie with Proxy
         * off and the recording rows uninhibited is mandatory. */
        if (*dial!=1 || !rec_movie_context()) return;
        if (check_og_source(1)) {
            boot_resume_state=-2;
            vlog("boot OG resume refused: 4K layers not verified stock");
            return;
        }
    } else {
        /* 5.7K preserves the existing Still recovery path; in Movie it uses
         * the same context/inhibit gate as an explicit picker choice. */
        if (*dial!=0 && (*dial!=1 || !rec_movie_context())) return;
    }
    g_busy=1;
    int rc=transition_locked(want);
    g_busy=0;
    boot_resume_state=rc ? -3 : 2;
    vlogf("boot OG one-shot resume result",rc ? rc : 1000+want);
}
#endif
static void set_video_standard(uint32_t region);
/* Picker order differs from legacy mode IDs (HD=2, 5.7K=3). */
static const int video_modes[] = { VM_STOCK, VM_OG4K, VM_OG57, VM_HDOS };
static int video_index(int mode)
{
    for (size_t i=0;i<REC_LEN(video_modes);++i)
        if (video_modes[i]==mode) return (int)i;
    return 0;
}
static void on_video_mode(PilotUiOption *opt, void *user)
{
    (void)user;
    if (!opt) return;
    int desired=VM_STOCK;
    int pending_choice=0;
#if PILOT_OG_INTENT_LAB
    /* The boot-time pending row is an explicit manual recovery action, not a
     * replay watchdog.  It is distinct from the native-restore pending row:
     * that one still means Movie > Standard and remains non-actionable. */
    pending_choice=(unsigned)opt->value==REC_LEN(video_modes) &&
                   (size_t)opt->choice_count>REC_LEN(video_modes) &&
                   !native_pending && !og4_fault && !recovery57 &&
                   (saved_gate==VM_OG4K || saved_gate==VM_OG57);
    if (pending_choice) desired=saved_gate;
#endif
    if (!pending_choice) {
        if ((unsigned)opt->value>=REC_LEN(video_modes)) {
            set_video_standard(UINT32_MAX); /* native-restore status row is not a mode */
            return;
        }
        desired=video_modes[opt->value];
    }
    if (pthread_mutex_trylock(&g_state_lock)) { set_video_standard(UINT32_MAX); return; }
#if PILOT_OG_INTENT_LAB
    boot_resume_state=0; /* user selection supersedes a pending startup */
#endif
    g_busy=1; vlogf("mode request",desired);
    int rc;
    if (desired!=VM_STOCK && !og_resolve_cells()) rc=-77;
    else if (desired!=VM_STOCK && fx_region()>=2) rc=-79;
    else rc=transition_locked(desired);
#if PILOT_OG_INTENT_LAB
    int save_failed=!rc && gate_policy!=PREF_DISABLED && !intent_save(desired);
    if (save_failed) vlog("OG preference write/readback failed; check card");
#endif
    g_busy=0; set_video_standard(g_cell_region ? *g_cell_region : UINT32_MAX);
    pthread_mutex_unlock(&g_state_lock);
    if (rc==0) {
#if PILOT_OG_INTENT_LAB
        if (save_failed) toast("Mode set; preference not saved");
        else
#endif
        if (desired==VM_OG57) toast("5.7K test; playback blocked");
        else if (desired==VM_OG4K) toast("Checking 4K OG settings...");
        else if (desired==VM_HDOS) toast("HD Oversampling - XAVC S HD");
        else toast("Video mode: stock");
        vlogf("mode switched to",desired);
    } else {
        if (og4_fault) toast("OG fault: stop; manual recovery required");
        else if (rc==-97) toast("HS 200M: CHANGE PRESET");
        else if (rc==-90) toast("Use Movie mode, Proxy off, exit S&Q");
        else if (rc==-91) toast("Sony rejected format, fps or bitrate");
        else if (rc==-92) toast("Restore pending: retry Standard in Movie");
        else if (rc==-79) toast("Select a supported video region");
        else if (rc==-72) toast("Check proxy and preset compatible 4K settings");
        else if (rc==-88) toast("5.7K mode busy; use Still to recover");
        else if (rc==-61 || rc==-62) toast("LCD state mismatch; check Standard");
        else if (rc==-89) toast("Playback guard unavailable; check module");
        else if (rc==-95) toast("5.7K pending camera validation");
        else if (rc==-94) toast("5.7K failed. Restore Standard in Still");
        else if (rc==-86) toast("Restore Standard first");
        else if (rc==-85) toast("Use Standard and XAVC S HD up to 60p");
        else if (rc==-77) toast("Open Gate refused: appFw cells not ready");
        else toast("Video mode failed - check settings");
        vlogf("mode switch failed",rc);
    }
}

#ifdef PILOT_HS_PROFILE_LAB
#include "hs_profile.inc"
#endif

static int os_native_ready(void)
{
    if (og4_fault || g_mode!=VM_STOCK || !g_appfw || !valid_bank(&bank_format) ||
        !valid_bank(&bank_fps_hd)) return 0;
    unsigned region=fx_region();
    unsigned fps=fx_get(bank_fps_hd.get)();
    if (!os_rate_ok(region,fps)) return 0;
    const struct bank *quality=quality_banks[2][fps];
    if (!valid_bank(quality)) return 0;
    const volatile uint32_t *movie=fx_ptr(0x293c9e4)();
    return movie && *movie==1 && region<2 && fx_exposure_category()!=2 &&
           fx_get(FX_PROXY_GET)()==1 && fx_get(bank_format.get)()==8 &&
           selectable(&bank_fps_hd,fps) && selectable(quality,fx_get(quality->get)()) &&
           fx_get(bank_fps_hd.get)()==fps && fx_region()==region;
}

static const char *const k_video_mode_choices[] = {
    "Standard", "4K Open Gate", "5.7K Open Gate (Test)", "HD Oversampling",
    "Pending: Movie > Standard"
};
#if PILOT_OG_INTENT_LAB
static void change_policy(PilotUiOption *,void *);
#endif
static void video_diagnostic(PilotUiOption *opt,void *unused)
{
    (void)unused;
    if(pthread_mutex_trylock(&g_state_lock)) { opt->action_text="Busy"; return; }
    int mode=pilot_videomodel_mode();
    if(mode<0 || video_route_fault()) opt->action_text="Check recovery";
    else if(!strcmp(opt->label,"Video Pipeline"))
        opt->action_text=mode==VM_OG4K ? "4K OG" : mode==VM_OG57 ? "5.7K OG" : mode==VM_HDOS ? "HD OS" : "Standard";
    else if (mode==VM_OG57) {
        struct rec_state a,b;
        opt->action_text=read_og57(&a) && read_og57(&b) && same_record(&a,&b) ?
            og57_label(a.fmt,a.quality) : "Unavailable";
    } else {
        struct rec_state a,b;
        opt->action_text="Unavailable";
        for(unsigned proxy=0;proxy<=1;proxy++) {
            if(!rec_snapshot_proxy(&a,proxy)) continue;
            if(rec_snapshot_proxy(&b,proxy) && same_record(&a,&b) && a.quality<REC_LEN(qualities) && qualities[a.quality])
                opt->action_text=qualities[a.quality]; /* Sony setting, not bitstream evidence */
            break;
        }
    }
    pthread_mutex_unlock(&g_state_lock);
}
static PilotUiOption g_opts[] = {
    {.label="Video Mode", .kind=PILOT_UI_OPT_ENUM, .value=VM_STOCK,
     .choices=k_video_mode_choices, .choice_count=4, .on_change=on_video_mode},
#if PILOT_OG_INTENT_LAB
    {.label="Remember Video Mode",.kind=PILOT_UI_OPT_BOOL,.on_change=change_policy},
    {.label="Auto Restore",.kind=PILOT_UI_OPT_BOOL,.on_change=change_policy},
#endif
    {.label="Video Pipeline",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=video_diagnostic},
    {.label="Encoder Status",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=video_diagnostic},
};
#if PILOT_OG_INTENT_LAB
static void sync_policy(void)
{
    g_opts[1].value=gate_policy!=PREF_DISABLED;
    g_opts[2].value=gate_policy==PREF_AUTO;
}
static void change_policy(PilotUiOption *opt,void *unused)
{
    (void)unused;
    if(pthread_mutex_trylock(&g_state_lock)) { sync_policy(); return; }
    int next=opt==g_opts+1 ? (opt->value ? (gate_policy ? gate_policy : PREF_MANUAL) : PREF_DISABLED) :
        (opt->value ? PREF_AUTO : (gate_policy ? PREF_MANUAL : PREF_DISABLED));
    int mode=g_mode==VM_STOCK ? saved_gate : g_mode;
    boot_resume_state=0;
    if(next==PREF_AUTO && gate_policy==PREF_DISABLED) toast("Enable Remember first");
    else if(pilot_videomodel_mode()<0 || video_route_fault() || !commit_intent(next,mode)) toast("Preference not saved");
    sync_policy(); set_video_standard(UINT32_MAX);
    pthread_mutex_unlock(&g_state_lock);
}
#endif

static void video_language(int language) { (void)language; }

/* Only UI-thread callers update the registered rows. on_apply rechecks the
 * live standard under the transaction lock before any mode change. */
static void set_video_standard(uint32_t region)
{
    (void)region;
    int mode=g_mode;
    int pending=mode==VM_STOCK && native_pending;
#if PILOT_OG_INTENT_LAB
    static const char *const wait4[]={"Standard","4K Open Gate","5.7K Open Gate (Test)","HD Oversampling","Apply saved 4K OG"};
    static const char *const wait57[]={"Standard","4K Open Gate","5.7K Open Gate (Test)","HD Oversampling","Apply saved 5.7K OG"};
    static const char *const cn4[]={"标准","4K OpenGate","5.7K OpenGate-测","1080P超采","应用上次 4K OG"};
    static const char *const cn57[]={"标准","4K OpenGate","5.7K OpenGate-测","1080P超采","应用上次 5.7K OG"};
    int want=saved_gate;
    int intent_pending=0;
    g_opts[0].choices=k_video_mode_choices;
    if (mode==VM_STOCK && !pending && !og4_fault && !recovery57 && want) {
        g_opts[0].choices=want==VM_OG4K ? wait4 : wait57;
        if (pilot_ui_get_language()==1) g_opts[0].choices=want==VM_OG4K ? cn4 : cn57;
        pending=1; intent_pending=1;
        /* Display only: the extra row is an explicit action, so keep the
         * cursor on the live mode instead of pre-selecting the apply row. */
    }
#endif
    g_opts[0].choice_count=REC_LEN(video_modes)+pending;
#if PILOT_OG_INTENT_LAB
    g_opts[0].value=intent_pending ? video_index(mode) :
                 pending ? (int)REC_LEN(video_modes) : video_index(mode);
#else
    g_opts[0].value=pending ? (int)REC_LEN(video_modes) : video_index(mode);
#endif
}

__attribute__((visibility("default")))
void pilot_og_refresh_menu_v1(void)
{
    uintptr_t base = find_so_base("appFw.so");
    const volatile uint32_t *cell = base ? ((fx_ptr_fn)(base + FX_REGION_PTR))() : NULL;
    set_video_standard(cell ? *cell : UINT32_MAX);
}

__attribute__((visibility("default")))
PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!api || api->abi_version < PILOT_ABI_VERSION || api->struct_size < sizeof(*api))
        return PILOT_STATUS_INVALID_ARGUMENT;
    if (!(api->feature_flags & PILOT_FEATURE_CP_MEMORY) || !api->cp_mem ||
        api->cp_mem->struct_size < offsetof(PilotCpMemApi, patch_async) + sizeof(api->cp_mem->patch_async) ||
        !api->cp_mem->read || !api->cp_mem->write)
        return PILOT_STATUS_UNSUPPORTED;
    g_api = api;
    cp = api->cp_mem;
#ifdef PILOT_OG_QEMU_TEST
    const char *module_name = "opengate.so";
#else
    const char *module_name = "pilot_videomodel.so";
#endif
#if PILOT_OG_INTENT_LAB
    saved_gate=intent_read();
    sync_policy();
    boot_resume_state=gate_policy==PREF_AUTO && (saved_gate==VM_OG4K || saved_gate==VM_OG57) ? 1 : 0;
    vlogf("saved OG choice; one-shot safe resume armed",boot_resume_state ? saved_gate : 0);
#endif
    pilot_og_refresh_menu_v1();
    video_language(pilot_ui_get_language());
    PilotStatus st = pilot_ui_register_options(module_name,g_opts,sizeof g_opts/sizeof g_opts[0]);
    if (st != PILOT_STATUS_OK) return st;
    pthread_mutex_lock(&g_state_lock);
    if (!g_monitor_started) {
        int prc = pthread_create(&g_monitor_tid, NULL, og_monitor_thread, NULL);
        if (prc == 0) g_monitor_started = 1;
        pthread_mutex_unlock(&g_state_lock);
        if (prc != 0) {
            vlogf("monitor thread create failed", prc);
            return PILOT_STATUS_SYSTEM;
        }
    } else {
        pthread_mutex_unlock(&g_state_lock);
    }
#if PILOT_OG_UNIFIED
    vlog("OG v4 unified: PAL HS50 / S50 order / proxy base / Movie57; map-locked rows");
#elif PILOT_OG4_ORDER_LAB
    vlog("OG4 order=1 HS_profile=0 proxy_lab=0 OG50=0");
#else
    vlog("OG4 order=0");
#endif
#if PILOT_OG_HS200_LAB
    vlog("HS200 LAB enabled: 4K OG PAL HS50 422 q8 Proxy off only");
#endif
#if PILOT_OG_HS100_LAB
    vlog("HS100 LAB enabled: 4K OG PAL HS50 422 q16 Proxy off only");
#endif
#if PILOT_OG57_HS422_LAB
    vlog("OG57 HS422 LAB NTSC 23.98p q16/q23 Proxy off only");
#endif
    vlogf("OG57 HS/S/S-I 320M test",PILOT_OG57_LAB);
    vlogf("OG57 Movie lab",PILOT_OG57_MOVIE_LAB);
#if PILOT_OG50_LAB
    vlog("PAL50 lab on");
#endif
#ifdef PILOT_HS_PROFILE_LAB
    vlog("HS profile lab on");
#endif
#if PILOT_OG_PROXY_TEST
    vlog("4K proxy lab: preserve native setting; geometry unverified");
#endif
    vlog("ready (Sony bank readback v3; explicit restore)");
    return st;
}
