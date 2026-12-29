/* ---------- libmpr in-process ---------- */
/* hex-only parser: avoids strtoull (isoc23 symbol versioning on newer glibc) */
static unsigned long long hexnum(const char **pp)
{
    unsigned long long v = 0;
    const char *p = *pp;
    while ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F')) {
        unsigned d = *p <= '9' ? (unsigned)(*p - '0') : (unsigned)((*p | 0x20) - 'a') + 10;
        v = (v << 4) | d;
        p++;
    }
    *pp = p;
    return v;
}

static uintptr_t find_so_base(const char *soname)
{
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return 0;
    char line[512];
    uintptr_t base = 0;
    while (fgets(line, sizeof(line), f)) {
        if (!strstr(line, soname)) continue;
        const char *cur = line;
        unsigned long long start = hexnum(&cur);
        if (*cur != '-') continue;
        cur++;
        (void)hexnum(&cur);  /* end */
        while (*cur == ' ') cur++;
        for (int i = 0; i < 4 && *cur && *cur != ' '; i++) cur++;
        if (*cur != ' ') continue;
        while (*cur == ' ') cur++;
        unsigned long long off = hexnum(&cur);
        if (off == 0) { base = (uintptr_t)start; break; }
        if (!base) base = (uintptr_t)(start - off);
    }
    fclose(f);
    return base;
}

static uintptr_t find_libmpr(void)
{
#ifdef OG_HOST_LIBMPR
    return (uintptr_t)OG_HOST_LIBMPR;
#else
    return find_so_base("libmpr.so");
#endif
}

/* data sites live in read-only pages: write through /proc/self/mem (which
 * bypasses page permissions), verify with a direct in-process read.
 * The two trailing entries are code sites: flush icache after writing. */
static int patch_libmpr(int apply, int *already)
{
    uintptr_t base = find_libmpr();
    if (!base) return -50;
    const struct vm_patch *mpr, *mg;
    struct vm_patch si_mpr[16], si_mg[16];
    size_t n, ng, code;
    if (profile57) {
        mpr=OG57_MPR; mg=OG57_MPR_GUARDS;
        n=sizeof OG57_MPR/sizeof *mpr;
        ng=sizeof OG57_MPR_GUARDS/sizeof *mg;
        code=OG57_NCODE;
    } else {
        /* og_xavcsi adds one comb-table data site and one VPRF code site.
         * Keep every data site ahead of the trailing code sites so the last
         * OG_LIBMPR_NCODE+OG_SI_NCODE entries remain the icache set. */
        size_t ld=sizeof OG_LIBMPR/sizeof *OG_LIBMPR-OG_LIBMPR_NCODE;
        size_t sd=sizeof OG_SI_MPR/sizeof *OG_SI_MPR-OG_SI_NCODE;
        memcpy(si_mpr,OG_LIBMPR,ld*sizeof *si_mpr);
        memcpy(si_mpr+ld,OG_SI_MPR,sd*sizeof *si_mpr);
        memcpy(si_mpr+ld+sd,OG_LIBMPR+ld,OG_LIBMPR_NCODE*sizeof *si_mpr);
        memcpy(si_mpr+ld+sd+OG_LIBMPR_NCODE,OG_SI_MPR+sd,
               OG_SI_NCODE*sizeof *si_mpr);
        mpr=si_mpr;
        n=ld+sd+OG_LIBMPR_NCODE+OG_SI_NCODE;
        code=OG_LIBMPR_NCODE+OG_SI_NCODE;
        ng=vm_patch_merge(si_mg,OG_LIBMPR_GUARDS,
                          sizeof OG_LIBMPR_GUARDS/sizeof *OG_LIBMPR_GUARDS,
                          OG_SI_MPR_GUARDS,sizeof OG_SI_MPR_GUARDS/sizeof *OG_SI_MPR_GUARDS);
        if (ng==(size_t)-1) return -54;
        mg=si_mg;
    }
    int memfd = open("/proc/self/mem", O_RDWR);
    if (memfd < 0) return -51;
    int allnew = 1, allold = 1;
    uint8_t buf[32];
    for (size_t i = 0; i < n; i++) {
        if (mpr[i].len>sizeof buf) { close(memfd); return -54; }
        uintptr_t a = base + mpr[i].addr;
        memcpy(buf, (const void *)a, mpr[i].len);
        const uint8_t *from = apply ? mpr[i].stock : mpr[i].patch;
        const uint8_t *to = apply ? mpr[i].patch : mpr[i].stock;
        if (memcmp(buf, from, mpr[i].len)) allold = 0;
        if (memcmp(buf, to, mpr[i].len)) allnew = 0;
    }
    if (allnew) { *already = 1; close(memfd); return 0; }
    if (!allold) { close(memfd); return -52; }
    /* the instructions surrounding the code sites pin the library's identity;
     * the kit writes nothing when any of them differs */
    {
        for (size_t i = 0; i < ng; i++) {
            if (mg[i].len > sizeof buf) { close(memfd); return -54; }
            memcpy(buf, (const void *)(base + mg[i].addr), mg[i].len);
            if (memcmp(buf, mg[i].stock, mg[i].len)) { close(memfd); return -54; }
        }
    }
    *already = 0;
    if (og4_probe) { close(memfd); return 0; }
    size_t attempted=0, landed=0;
    int incomplete=0;
    for (size_t i=0;i<n;i++) {
        const struct vm_patch *p=mpr+i;
        char *a=(char *)(base+p->addr);
        const uint8_t *to=apply ? p->patch : p->stock;
        if (memcmp(a,apply ? p->stock : p->patch,p->len)) { incomplete=1; goto undo; }
        attempted=i+1;
        ssize_t wr=pwrite(memfd,to,p->len,(off_t)a);
        landed=wr>0 ? (size_t)wr : 0;
        if (i>=n-code) __builtin___clear_cache(a,a+p->len);
        if (landed!=p->len || memcmp(a,to,p->len)) goto undo;
    }
    close(memfd);
    return 1;
undo:
    for (size_t j=attempted;j>0;j--) {
        const struct vm_patch *p=mpr+j-1;
        char *a=(char *)(base+p->addr);
        const uint8_t *back=apply ? p->stock : p->patch;
        const uint8_t *to=apply ? p->patch : p->stock;
        size_t k=j==attempted ? landed : p->len;
        if (!memcmp(a,back,p->len)) continue;
        if (k>p->len || memcmp(a,to,k) || memcmp(a+k,back+k,p->len-k)) { incomplete=1; continue; }
        ssize_t wr=pwrite(memfd,back,k,(off_t)a);
        if (j-1>=n-code) __builtin___clear_cache(a,a+p->len);
        if (wr!=(ssize_t)k || memcmp(a,back,p->len)) incomplete=1;
    }
    close(memfd);
    return incomplete ? -93 : -53;
}

/* ---------- native recording-setting enforcement ---------- */
typedef uint32_t (*fx_get_fn)(void);
typedef void (*fx_set_fn)(uint32_t);
typedef const volatile uint32_t *(*fx_ptr_fn)(void);

static uintptr_t g_appfw;
static const volatile uint32_t *g_cell_fmt;
static const volatile uint32_t *g_cell_fps;
static const volatile uint32_t *g_cell_rec25;
static const volatile uint32_t *g_cell_rec24;
static const volatile uint32_t *g_cell_proxy;
static const volatile uint32_t *g_cell_region;
static const volatile uint32_t *g_cell_expo;

static fx_get_fn fx_get(uint32_t off) { return (fx_get_fn)(g_appfw + off); }
static fx_set_fn fx_set(uint32_t off) { return (fx_set_fn)(g_appfw + off); }
static fx_ptr_fn fx_ptr(uint32_t off) { return (fx_ptr_fn)(g_appfw + off); }

static int og_resolve_cells(void)
{
    if (!g_appfw) g_appfw = find_so_base("appFw.so");
    if (!g_appfw) return 0;
    if (!g_cell_fmt) g_cell_fmt = fx_ptr(FX_FMT_PTR)();
    if (!g_cell_fps) g_cell_fps = fx_ptr(FX_FPS_S4K_PTR)();
    if (!g_cell_rec25) g_cell_rec25 = fx_ptr(FX_REC_S4K25_PTR)();
    if (!g_cell_rec24) g_cell_rec24 = fx_ptr(FX_REC_S4K24_PTR)();
    if (!g_cell_proxy) g_cell_proxy = fx_ptr(FX_PROXY_PTR)();
    if (!g_cell_region) g_cell_region = fx_ptr(FX_REGION_PTR)();
    if (!g_cell_expo) g_cell_expo = fx_ptr(FX_EXPO_SMS_PTR)();
    return g_cell_fmt && g_cell_fps && g_cell_rec25 && g_cell_rec24 &&
           g_cell_proxy && g_cell_region && g_cell_expo;
}

static uint32_t fx_region(void)
{
    const volatile uint32_t *p = g_cell_region ? g_cell_region : fx_ptr(FX_REGION_PTR)();
    return p ? *p : 0xffffffffu;
}
static uint32_t fx_exposure_category(void)
{
    const volatile uint32_t *p = g_cell_expo ? g_cell_expo : fx_ptr(FX_EXPO_SMS_PTR)();
    return p ? *p : 0xffffffffu;
}
#include "recording.inc"
static _Atomic unsigned og_fmt=7;
static _Atomic unsigned og_proxy=1; /* preserve selected Sony state; no proxy setter during entry */
static unsigned og_codecs; /* allowed Sony format IDs, frozen during enforcement */
static int og_rate(unsigned fmt,unsigned region,unsigned rate)
{
    if (profile57) return region<=1 && rate==(region ? 3u : 4u) &&
                          (fmt==7 || fmt==9 || (!region && fmt==6));
    if (fmt==9) {
        /* XAVC S-I 4K (og_xavcsi_fx30_601): NTSC 29.97p/23.98p, PAL 25p only;
         * 59.94p/50p and S&Q are explicitly outside the upstream patch. */
        if (region==0) return rate==2 || rate==4;
        if (region==1) return rate==3;
        return 0;
    }
    if (fmt!=6 && fmt!=7) return 0;
    if (region==0) return rate==4;
    if (region==1) return (fmt==6 && rate==1) || (fmt==7 && (rate==1 || rate==3));
    return 0;
}
static int rec24_ok(uint32_t v)
{
    return v == FX_REC_100M422 || v == FX_REC_100M420 || v == FX_REC_60M;
}
static int rec25_ok(uint32_t v)
{
    return v == FX_REC_140M422 || v == FX_REC_100M420 || v == FX_REC_60M;
}

static int og_quality(const struct bank *b,unsigned value)
{
    if (!bank_item(b,value)) return 0;
    if (profile57) return og57_quality(b,value);
    if (b==&bank_hs24) return value==16 || value==17 || value==23 || value==24 || value==27;
#if PILOT_OG_HS200_LAB
    /* HS50 shares its Sony quality bank with HS60. Only the frozen PAL
     * HS50 route with Proxy off owns this diagnostic exception. */
    if (b==&bank_hs50 && value==8) return pal50_active && og_proxy==1;
#endif
#if PILOT_OG_HS100_LAB
    if (b==&bank_hs50 && value==FX_REC_100M422) return pal50_active && og_proxy==1;
#endif
    if (b==&bank_hs50) return value==12 || value==21 || value==26;
    if (b==&bank_s24) return rec24_ok(value);
    if (b==&bank_s25) return rec25_ok(value);
    /* S-I 4K quality banks each carry a single native record-setting row;
     * bank_item() above already pinned the value, nothing else to restrict. */
    if (b==&bank_si30 || b==&bank_si25 || b==&bank_si24) return 1;
    return b==&bank_s50;
}
#include "native_profile.inc"
static int route_matches(unsigned fmt,unsigned region,unsigned fps)
{
#if PILOT_OG_UNIFIED
    /* The PAL 50p encoder table is a superset: HS 50p and XAVC S 25/50p share
     * one active memory design.  Once that table owns the session the codec may
     * move between the two 4K rows without going through Standard; HD, DCI and
     * S-I stay outside the OG menu hooks. */
    if (pal50_active) return og_rate(fmt,region,fps) && region==1 && og_proxy==1;
    return profile57 || og_route(region,fmt,fps,og_proxy)==route4;
#else
    (void)fmt; (void)region; (void)fps; return 1;
#endif
}
static int og_destination(unsigned fmt,unsigned region,unsigned fps)
{
    if (!route_matches(fmt,region,fps) || !og_rate(fmt,region,fps)) return 0;
    const struct bank *b=quality_banks[fmt-6][fps];
    return og_quality(b,fx_get(b->get)());
}
static fx_set_fn orig_fmt_set,orig_fps_set,orig_rec25_set,orig_rec24_set,orig_proxy_set;
static fx_set_fn orig_hsfps,orig_hs24,orig_hs50,orig_s50;
static fx_set_fn orig_sifps,orig_si30,orig_si25,orig_si24;
static int og_fallback_rate(unsigned fmt,unsigned region)
{
    const struct bank *b=rate_banks[fmt-6];
    for (size_t i=0;i<REC_LEN(b->row);i++) {
        unsigned v=b->row[i].value;
        if (bank_item(b,v) && og_rate(fmt,region,v) && route_matches(fmt,region,v)) return (int)v;
    }
    return -1;
}
static int og_fallback_quality(const struct bank *b)
{
    for (int pass=0;pass<2;pass++) {
        for (size_t i=0;i<REC_LEN(b->row);i++) {
            unsigned v=b->row[i].value;
            if (!bank_item(b,v) || !og_quality(b,v)) continue;
            if (!pass && b==&bank_hs50 && (v==8 || v==FX_REC_100M422)) continue;
            return (int)v;
        }
    }
    return -1;
}
static void og_normalize_target(unsigned fmt,unsigned region)
{
    const struct bank *rate=rate_banks[fmt-6];
    unsigned fps=fx_get(rate->get)();
    if (!og_rate(fmt,region,fps) || !route_matches(fmt,region,fps)) {
        int fallback=og_fallback_rate(fmt,region);
        if (fallback>=0) {
            fx_set(rate->set)((uint32_t)fallback);
            fps=fx_get(rate->get)();
            vlogf("4K codec frame rate matched",(int)fps);
        }
    }
    if (!og_rate(fmt,region,fps) || !route_matches(fmt,region,fps)) return;
    const struct bank *quality=quality_banks[fmt-6][fps];
    if (!quality) return;
    unsigned value=fx_get(quality->get)();
    if (!og_quality(quality,value)) {
        int fallback=og_fallback_quality(quality);
        if (fallback>=0) {
            fx_set(quality->set)((uint32_t)fallback);
            vlogf("4K codec rec setting matched",(int)fx_get(quality->get)());
        }
    }
}
#include "og57_switch.inc"
static void hook_fmt_set(uint32_t v) {
    if (og4_fault) return;
    if (v==og_fmt) { orig_fmt_set(v); return; }
    if (v!=6 && v!=7 && v!=9) {
        toast("Restore Standard before changing codec");
        return;
    }
    if (pthread_mutex_trylock(&g_state_lock)) return;
    unsigned region=fx_region();
    if (g_mode==VM_OG57 && profile57 && !g_busy && (og_codecs & (1u<<v)) &&
        fx_get(FX_FMT_GET)()==og_fmt) {
        if (!og57_select(v,region)) toast("5.7K codec rejected; check Standard");
    } else if (g_mode==VM_OG4K && !g_busy && !profile57 && (og_codecs & (1u<<v)) &&
        fx_get(FX_FMT_GET)()==og_fmt && og_fallback_rate(v,region)>=0) {
        orig_fmt_set(v);
        if (fx_get(FX_FMT_GET)()==v) {
            og_fmt=v;
            og_normalize_target(v,region);
        }
    } else toast("Restore Standard before changing codec");
    pthread_mutex_unlock(&g_state_lock);
}
static void hook_fps_set(uint32_t v) {
    if (!og4_fault && og_fmt==7 && og_destination(7,fx_region(),v)) orig_fps_set(v);
}
static void hook_hsfps(uint32_t v) {
    if (!og4_fault && og_fmt==6 && og_destination(6,fx_region(),v)) orig_hsfps(v);
}
static int active_quality(const struct bank *b, unsigned v) {
    if (og4_fault) return 0;
    unsigned fps=fx_get(rate_banks[og_fmt-6]->get)();
    return route_matches(og_fmt,fx_region(),fps) && og_rate(og_fmt,fx_region(),fps) && quality_banks[og_fmt-6][fps]==b && og_quality(b,v);
}
static void hook_sifps(uint32_t v) {
    if (!og4_fault && og_fmt==9 && og_destination(9,fx_region(),v)) orig_sifps(v);
}
static void hook_rec25_set(uint32_t v) { if (active_quality(&bank_s25,v)) orig_rec25_set(v); }
static void hook_rec24_set(uint32_t v) { if (active_quality(&bank_s24,v)) orig_rec24_set(v); }
static void hook_s50(uint32_t v) { if (active_quality(&bank_s50,v)) orig_s50(v); }
static void hook_hs24(uint32_t v) { if (active_quality(&bank_hs24,v)) orig_hs24(v); }
static void hook_hs50(uint32_t v) { if (active_quality(&bank_hs50,v)) orig_hs50(v); }
static void hook_si30(uint32_t v) { if (active_quality(&bank_si30,v)) orig_si30(v); }
static void hook_si25(uint32_t v) { if (active_quality(&bank_si25,v)) orig_si25(v); }
static void hook_si24(uint32_t v) { if (active_quality(&bank_si24,v)) orig_si24(v); }
static void hook_proxy_set(uint32_t v) { if (!og4_fault && v==og_proxy) orig_proxy_set(v); }
struct setter_hook {
    uint32_t parent;
    fx_set_fn *original;
    fx_set_fn replacement;
    uintptr_t saved;
    int active;
};
static struct setter_hook setter_hooks[] = {
    { FX_FMT_PARENT, &orig_fmt_set, hook_fmt_set, 0, 0 },
    { FX_FPS_S4K_PARENT, &orig_fps_set, hook_fps_set, 0, 0 },
    { FX_REC_S4K25_PARENT, &orig_rec25_set, hook_rec25_set, 0, 0 },
    { FX_REC_S4K24_PARENT, &orig_rec24_set, hook_rec24_set, 0, 0 },
    { 0x43dd5a8, &orig_hsfps, hook_hsfps, 0, 0 },
    { 0x43f6b30, &orig_hs50, hook_hs50, 0, 0 },
    { 0x43ece98, &orig_hs24, hook_hs24, 0, 0 },
    { 0x43f3540, &orig_s50, hook_s50, 0, 0 },
    { bank_fps_si.parent, &orig_sifps, hook_sifps, 0, 0 },
    { bank_si30.parent, &orig_si30, hook_si30, 0, 0 },
    { bank_si25.parent, &orig_si25, hook_si25, 0, 0 },
    { bank_si24.parent, &orig_si24, hook_si24, 0, 0 },
    { FX_PROXY_PARENT, &orig_proxy_set, hook_proxy_set, 0, 0 },
};

/* Leave Sony's visibility / region predicates intact. Only replace the
 * inhibit callback on verified rows outside the active mode's profile. */
static struct { uintptr_t slot, saved; } grey_rows[56];
static size_t grey_count;
static uint32_t video_inhibit(void) { return 1; }
static int video_rate_ok(int mode, unsigned format, unsigned region, unsigned fps)
{
    if (region > 1) return 0;
    /* The Sony row must match the AV map selected at entry, just like
     * the setter and the monitor. Change map only via Standard. */
    if (mode == VM_OG4K) return og_rate(format,region,fps) && route_matches(format,region,fps);
    return mode == VM_HDOS && os_rate_ok(region,fps);
}

/* Quality IDs are bank-local. A shared 25/30 or 50/60 bank stays native
 * when at least one permitted rate in this standard uses it. */
static int video_quality_ok(int mode, unsigned format, unsigned region, const struct bank *bank, unsigned value)
{
    if (!bank_item(bank,value)) return 0;
    for (unsigned fps=0; fps<5; ++fps) {
        if (!video_rate_ok(mode,format,region,fps) || quality_banks[format-6][fps] != bank) continue;
        if (mode == VM_HDOS) return 1;
        return og_quality(bank,value);
    }
    return 0;
}

/* Menu parents/rows are in RELRO read-only pages on FX30, even though their
 * content is runtime-relocated data. Write through /proc/self/mem, as with
 * libmpr, and verify with an ordinary in-process read. */
static int write_ptr(uintptr_t where, uintptr_t value)
{
    int fd = open("/proc/self/mem", O_RDWR);
    if (fd < 0) return -81;
    ssize_t wr = pwrite(fd, &value, sizeof(value), (off_t)where);
    close(fd);
    if (wr != (ssize_t)sizeof(value)) return -82;
    __sync_synchronize();
    uintptr_t verify = 0;
    memcpy(&verify, (const void *)where, sizeof(verify));
    return verify == value ? 0 : -83;
}

static int enforcement_restore(void);

static int grey_restore(void)
{
    while (grey_count) {
        size_t i = grey_count-1;
        uintptr_t slot = grey_rows[i].slot;
        if (!rec_equal(slot,grey_rows[i].saved,8) &&
            (!rec_equal(slot,(uintptr_t)video_inhibit,8) || write_ptr(slot,grey_rows[i].saved))) return -84;
        --grey_count;
    }
    return 0;
}
static int grey_row(const struct bank *b,const struct bank_row *r)
{
    if (grey_count >= REC_LEN(grey_rows)) return -84;
    uintptr_t a = g_appfw+r->va, slot = a+FX_ROW_INHIBIT_OFF;
    if (!rec_equal(a+0x40,r->value,4) || !rec_equal(a+0x44,b->pid,4) ||
        !rec_equal(a+0x38,g_appfw+r->show,8) || !rec_equal(slot,g_appfw+r->inhibit,8)) return -84;
    grey_rows[grey_count].slot = slot;
    grey_rows[grey_count++].saved = g_appfw+r->inhibit;
    return write_ptr(slot,(uintptr_t)video_inhibit);
}
static int grey_codec(int mode,unsigned region,unsigned fmt)
{
    const struct bank *banks[8];
    size_t nb=0;
    banks[nb++]=rate_banks[fmt-6];
    for (unsigned k=0;k<5;k++) {
        const struct bank *b=quality_banks[fmt-6][k];
        if (!b) continue; /* HS has no 25/30 bank */
        size_t j;
        for (j=0;j<nb;j++) if (banks[j]==b) break;
        if (j==nb) banks[nb++]=b;
    }
    for (size_t k=0;k<nb;k++) {
        const struct bank *b=banks[k];
        if (!valid_bank(b)) goto fail;
        for (size_t i=0; i<REC_LEN(b->row) && b->row[i].va; ++i) {
            const struct bank_row *r = &b->row[i];
            if (k==0 ? video_rate_ok(mode,fmt,region,r->value) :
                video_quality_ok(mode,fmt,region,b,r->value)) continue;
            if (grey_row(b,r)) goto fail;
        }
    }
    return 0;
fail:
    (void)grey_restore();
    return -84;
}

static int grey_apply(int mode)
{
    unsigned region=fx_region(),fmt=mode==VM_OG4K ? og_fmt : 8;
    if (grey_count || region>1 || (mode!=VM_OG4K && mode!=VM_HDOS) || fmt<6 || fmt>9) return -84;
    unsigned codecs=mode==VM_OG4K ? og_codecs : 0;
    codecs|=1u<<fmt;
    for (unsigned f=6; f<=11; ++f)
        if ((codecs & (1u<<f)) && grey_codec(mode,region,f)) return -84;
    /* The format rows freeze to the codecs this mode exposes; HD OS keeps
     * only its own fmt8 row, OG keeps every codec bit in og_codecs. */
    {
        const struct bank *b=&bank_format;
        if (!valid_bank(b)) return -84;
        for (size_t i=0; i<REC_LEN(b->row) && b->row[i].va; ++i)
            if (!(codecs & (1u<<b->row[i].value)) && grey_row(b,&b->row[i])) return -84;
    }
    return 0;
}

static int enforcement_apply(void)
{
    if (!g_appfw) return -80;
    if (grey_apply(VM_OG4K)) return -84;
    for (size_t i = 0; i < sizeof(setter_hooks) / sizeof(setter_hooks[0]); i++) {
        struct setter_hook *h = &setter_hooks[i];
        uintptr_t slot = g_appfw + h->parent + FX_PARENT_SET_OFF;
        if (!h->active) {
            memcpy(&h->saved, (const void *)slot, sizeof(h->saved));
            *h->original = (fx_set_fn)h->saved;
        }
        int rc = write_ptr(slot, (uintptr_t)h->replacement);
        if (rc) {
            enforcement_restore();
            return rc;
        }
        h->active = 1;
    }
    return 0;
}

static int enforcement_restore(void)
{
    if (!g_appfw) return -80;
    for (size_t i = sizeof(setter_hooks) / sizeof(setter_hooks[0]); i-- > 0;) {
        struct setter_hook *h = &setter_hooks[i];
        if (!h->active) continue;
        uintptr_t slot=g_appfw+h->parent+FX_PARENT_SET_OFF;
        if (!rec_equal(slot,h->saved,8) &&
            (!rec_equal(slot,(uintptr_t)h->replacement,8) || write_ptr(slot,h->saved))) return -84;
        h->active = 0;
    }
    return grey_restore();

}

/* Read Sony settings before changing any layer. Never rewrite a user's codec,
 * frame rate, chroma or bitrate as a side effect of enabling Open Gate. */
static int og_prepare_settings(void)
{
    if (!og_resolve_cells()) return -77;
    if (fx_exposure_category()==2) return -71;
    if (profile57) og_proxy=1;
    if (!og_proxy_allowed(og_proxy,profile57) || fx_get(FX_PROXY_GET)()!=og_proxy ||
        *g_cell_proxy!=og_proxy) return -72;
    const struct bank *banks[]={&bank_format,&bank_fps_hs,&bank_fps_s,&bank_fps_si,
        &bank_hs24,&bank_hs50,&bank_s24,&bank_s25,&bank_s50,
        &bank_si30,&bank_si25,&bank_si24};
    for (size_t i=0;i<REC_LEN(banks);i++) if (!valid_bank(banks[i])) return -77;
    if (!rec_equal(g_appfw+FX_PROXY_PARENT+FX_PARENT_SET_OFF,g_appfw+FX_PROXY_SET,8)) return -77;
    unsigned fmt=fx_get(FX_FMT_GET)(), region=fx_region();
    if (fmt!=6 && fmt!=7 && fmt!=9) return -73;
    const struct bank *rate=rate_banks[fmt-6];
    unsigned fps=fx_get(rate->get)();
    if (!og_rate(fmt,region,fps)) return -74;
    const struct bank *quality=quality_banks[fmt-6][fps];
    unsigned value=fx_get(quality->get)();
    if (!og_quality(quality,value) || !selectable(quality,value)) return -75;
    if (fx_region()!=region || fx_get(FX_FMT_GET)()!=fmt || fx_get(rate->get)()!=fps ||
        fx_get(quality->get)()!=value) return -77;
    og_fmt=fmt;
    og_codecs=profile57 ? og57_codecs(region) : 1u<<fmt;
    if (profile57) {
        if (!(og_codecs & (1u<<fmt))) return -73;
        vlogf("5.7K codec mask",(int)og_codecs);
        return 0;
    }
#if PILOT_OG50_LAB
    /* Freeze the table choice until restore. Switching codec in PAL must go
     * through Standard so the encoder map and codec cannot diverge. */
#if PILOT_OG_UNIFIED
    if (!route_matches(fmt,region,fps)) return -74;
    pal50_active=og_proxy==1 && !profile57 && region==1;
    if (!profile57) og_codecs=(1u<<6)|(1u<<7)|(1u<<9);
    if (!profile57) vlogf(pal50_active ? "4K PAL unified HS/S/SI 25/50 map" : "4K map 0=base 1=HS50 2=order",route4);
#else
    pal50_active=use_pal50(profile57,region,fmt,fps);
#endif
    if (!profile57 && region==1) {
        if (pal50_active && quality==&bank_hs50) {
            const char *tag=value==8 ? "HS200 LAB enforcement 422 quality" :
                value==FX_REC_100M422 ? "HS100 LAB enforcement 422 quality" : "PAL50 HS 420 quality";
            vlogf(tag,(int)value);
        }
        return 0;
    }
#endif
    /* Do not silently rewrite an inactive codec's stored fps or quality.
     * The 13-fmt pairing only exists for the HS/S couple; S-I has no pair. */
    if (og_proxy==1 && !profile57 && (fmt==6 || fmt==7)) {
        unsigned alt=13-fmt;
        if (og_destination(alt,region,fx_get(rate_banks[alt-6]->get)()))
            og_codecs|=1u<<alt;
    }
    return 0;
}

/* FX30 6.01 lcd32dsq_fx30_v1 is the rear-screen step for both tall
 * picture sizes. It is independent of clip playback and HDMI. */
#ifndef PILOT_OG57_LCD_LAB
#define PILOT_OG57_LCD_LAB 0
#endif
static int lcd_guards(void)
{
    uint8_t buf[16];
    for (size_t i=0;i<REC_LEN(OG_LCD_GUARDS);i++) {
        const struct vm_patch *g=&OG_LCD_GUARDS[i];
        if (g->len>sizeof buf || cp_read(g->addr,buf,g->len) ||
            memcmp(buf,g->stock,g->len)) return -61;
    }
    return 0;
}
#if PILOT_OG57_LCD_LAB
static int lcd57_preflight(void)
{
    if (lcd_guards()) return -61;
    for (size_t i=0;i<REC_LEN(OG_LCD);i++) {
        const struct vm_patch *p=&OG_LCD[i];
        uint8_t buf[4];
        if (p->len!=sizeof buf || cp_read(p->addr,buf,p->len) ||
            memcmp(buf,p->stock,p->len)) return -62;
    }
    return 0;
}
#endif
static int lcd_layer(int apply,int *already)
{
    if ((apply || og4_probe) && lcd_guards()) return -61;
    return cp_patch_set(OG_LCD,REC_LEN(OG_LCD),apply,already);
}

