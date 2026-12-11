/* pilot_opengate - FX30 6.01 video modes: 4K Open Gate + HD oversampling.
 *
 * RAM-only. Everything is verify-before-write with rollback, following the
 * camera-validated layer order of fx30-open-gate-test:
 *   apply:   CP tables -> stored records -> output size -> av-cam encoder
 *            data (/dev/mem) -> libmpr (in-process) -> lcd screen
 *   restore: exact reverse.
 * 5.7K is NOT exposed (never run on any camera). Frame-rate/codec menu
 * enforcement hooks are a documented TODO, not implemented here: users must
 * follow the docs (XAVC S 4K 23.98p/25p only).
 */
#define _GNU_SOURCE
#include "pilot.h"
#include "pilot_ui.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__aarch64__) && defined(__GLIBC__)
__asm__(".symver dlopen,dlopen@GLIBC_2.17");
__asm__(".symver dlclose,dlclose@GLIBC_2.17");
__asm__(".symver dlerror,dlerror@GLIBC_2.17");
#endif

PILOT_DECLARE_MODULE_MODEL();
#include "fx30_vm_tables.h"

#define AVCAM_PHYS 0x401000000UL
#define CP_LO 0x108000u
#define CP_HI 0x10000000u

enum { VM_STOCK = 0, VM_OG4K = 1, VM_HDOS = 2 };
enum layer_bit { L_TABLES = 1, L_RECS = 2, L_OUTSZ = 4, L_AVCAM = 8,
                 L_LIBMPR = 16, L_LCD = 32 };

static const PilotApi *g_api;
static const PilotCpMemApi *cp;
static int g_mode = VM_STOCK;
static int g_desired = VM_STOCK;
static int g_screen = 1;
static volatile int g_busy;

/* ---------- logging ---------- */
static void vlog(const char *msg)
{
    char line[160];
    int n = snprintf(line, sizeof(line), "opengate: %s", msg);
    if (n <= 0) return;
    if (g_api->mlog && g_api->mlog->print) (void)g_api->mlog->print(g_api->mlog, line);
    else if (g_api->log && g_api->log->print) (void)g_api->log->print(line);
}
static void vlogf(const char *what, int rc)
{
    char b[96];
    snprintf(b, sizeof(b), "%s rc=%d", what, rc);
    vlog(b);
}

/* ---------- toast (framework-level, degrades silently if absent) ---------- */
static void toast(const char *text)
{
    typedef PilotStatus (*ctext_fn)(const char *, int, int, int, int, const char *, uint32_t);
    typedef PilotStatus (*show_fn)(const char *, uint32_t);
    union { void *o; ctext_fn f; } c;
    c.o = dlsym(RTLD_DEFAULT, "pilot_canvas_text_set_v1");
    if (c.o) { (void)c.f("ogate", 0, 36, 480, 32, text, 4000); return; }
    union { void *o; show_fn f; } sh;
    sh.o = dlsym(RTLD_DEFAULT, "pilot_ui_text_show_v1");
    if (sh.o) (void)sh.f(text, 4000);
}

/* ---------- cp primitives ---------- */
static int cp_read(uint32_t addr, void *out, size_t len)
{
    return cp->read(addr, out, len) == PILOT_STATUS_OK ? 0 : -1;
}
static int cp_write(uint32_t addr, const void *in, size_t len)
{
    return cp->write(addr, in, len) == PILOT_STATUS_OK ? 0 : -1;
}

/* verify all stock; write all; verify all patch. rollback on failure.
 * returns 1 written, 0 already-in-target, <0 failure */
static int cp_patch_set(const struct vm_patch *set, size_t n, int apply, int *already)
{
    uint8_t buf[512];
    int allnew = 1, allold = 1;
    for (size_t i = 0; i < n; i++) {
        if (set[i].len > sizeof(buf)) return -10;
        if (cp_read(set[i].addr, buf, set[i].len)) return -11;
        const uint8_t *from = apply ? set[i].stock : set[i].patch;
        const uint8_t *to = apply ? set[i].patch : set[i].stock;
        if (memcmp(buf, from, set[i].len) != 0) allold = 0;
        if (memcmp(buf, to, set[i].len) != 0) allnew = 0;
    }
    if (allnew) { *already = 1; return 0; }
    if (!allold) return -12;                 /* mixed/foreign state: refuse */
    *already = 0;
    size_t written = 0;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *to = apply ? set[i].patch : set[i].stock;
        if (cp_write(set[i].addr, to, set[i].len)) break;
        if (cp_read(set[i].addr, buf, set[i].len) || memcmp(buf, to, set[i].len)) break;
        written++;
    }
    if (written == n) return 1;
    for (size_t j = 0; j < written; j++) {
        const uint8_t *back = apply ? set[j].stock : set[j].patch;
        (void)cp_write(set[j].addr, back, set[j].len);
    }
    return -13;
}

/* ---------- stored records layer ---------- */
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static int badptr(uint32_t v) { return (v & 3) || v < CP_LO || v >= CP_HI; }

/* locate the runtime record addresses of the 5 modes through the kit's
 * pointer chain: sensor object 0x13bd0d8 -> control+0x690 -> drive-param
 * object -> count(+4), ids(+8), records base(+0x10). */
static int find_records(uint32_t addrs[VM_N_RECS])
{
    uint8_t b[0x20];
    if (cp_read(0x13bd0d8u, b, 4)) return -1;
    uint32_t ctrl = rd32(b);
    if (badptr(ctrl) || cp_read(ctrl + 0x690u, b, 4)) return -1;
    uint32_t obj = rd32(b);
    if (badptr(obj) || cp_read(obj, b, 0x18)) return -1;
    uint32_t count = rd32(b + 4), ids = rd32(b + 8), base = rd32(b + 0x10);
    if (!count || count > 64 || badptr(ids) || badptr(base)) return -1;
    uint8_t idbuf[256];
    if (cp_read(ids, idbuf, count * 4)) return -1;
    for (int r = 0; r < VM_N_RECS; r++) {
        uint32_t index = 0xff;
        for (uint32_t i = 0; i < count; i++)
            if (rd32(idbuf + 4 * i) == OG_RECS[r].mode && index == 0xff) index = i;
        if (index == 0xff) return -2;
        addrs[r] = base + index * VM_REC_SIZE;
        if (addrs[r] + VM_REC_SIZE > CP_HI) return -2;
    }
    return 0;
}

static void rec_bytes(const struct vm_rec *r, int variant, int patchside, uint8_t *out)
{
    const uint8_t *src =
        variant == 0 ? (patchside ? r->patch_ntsc : r->stock_ntsc)
                     : (patchside ? r->patch_pal : r->stock_pal);
    memcpy(out, src, VM_REC_BYTES);
}

static int recs_holds(const uint32_t addrs[VM_N_RECS], int variant, int patchside)
{
    uint8_t rec[VM_REC_SIZE], want[VM_REC_BYTES];
    for (int r = 0; r < VM_N_RECS; r++) {
        if (cp_read(addrs[r], rec, VM_REC_SIZE)) return -1;
        rec_bytes(&OG_RECS[r], variant, patchside, want);
        for (int i = 0; i < VM_REC_BYTES; i++)
            if (rec[OG_RECS[r].offs[i]] != want[i]) return 0;
    }
    return 1;
}

/* exactly one timing variant must fit every record (stock or patch side) */
static int recs_detect(const uint32_t addrs[VM_N_RECS])
{
    int fits = 0;
    for (int v = 0; v < 2; v++) {
        int s = recs_holds(addrs, v, 0), p = recs_holds(addrs, v, 1);
        if (s < 0 || p < 0) return -1;
        if (s || p) fits |= 1 << v;
    }
    return fits;
}

static int patch_records(int apply, int *already)
{
    uint32_t addrs[VM_N_RECS];
    int rc = find_records(addrs);
    if (rc) return -20 + rc;
    int fits = recs_detect(addrs);
    if (fits != 1 && fits != 2) return -30;  /* 0: neither variant; 3: ambiguous */
    int variant = fits == 1 ? 0 : 1;
    int s = recs_holds(addrs, variant, 0), p = recs_holds(addrs, variant, 1);
    if (s < 0 || p < 0) return -31;
    if (apply ? p : s) { *already = 1; return 0; }
    if (apply ? !s : !p) return -32;

    uint8_t rec[VM_REC_SIZE], want[VM_REC_BYTES];
    int written[VM_N_RECS] = {0};
    int fail = 0;
    for (int r = 0; r < VM_N_RECS; r++) {
        rec_bytes(&OG_RECS[r], variant, apply, want);
        if (cp_read(addrs[r], rec, VM_REC_SIZE)) { fail = 1; break; }
        for (int i = 0; i < VM_REC_BYTES; i++) rec[OG_RECS[r].offs[i]] = want[i];
        if (cp_write(addrs[r], rec, VM_REC_SIZE)) { fail = 1; break; }
        written[r] = 1;
    }
    int ok = !fail;
    if (ok) {
        for (int r = 0; r < VM_N_RECS && ok; r++) {
            if (cp_read(addrs[r], rec, VM_REC_SIZE)) { ok = 0; break; }
            rec_bytes(&OG_RECS[r], variant, apply, want);
            for (int i = 0; i < VM_REC_BYTES; i++)
                if (rec[OG_RECS[r].offs[i]] != want[i]) { ok = 0; break; }
        }
    }
    if (ok) { *already = 0; return 1; }
    for (int r = 0; r < VM_N_RECS; r++) {
        if (!written[r]) continue;
        rec_bytes(&OG_RECS[r], variant, !apply, want);
        if (cp_read(addrs[r], rec, VM_REC_SIZE)) continue;
        for (int i = 0; i < VM_REC_BYTES; i++) rec[OG_RECS[r].offs[i]] = want[i];
        (void)cp_write(addrs[r], rec, VM_REC_SIZE);
    }
    return -33;
}

/* ---------- av-cam encoder data via /dev/mem (data tables only, no code) ---- */
static int patch_avcam(int apply, int *already)
{
    int fd = open("/dev/mem", O_RDWR);
    if (fd < 0) return -40;
    size_t n = sizeof(OG_AVCAM) / sizeof(OG_AVCAM[0]);
    uint32_t lo = ~0u, hi = 0;
    for (size_t i = 0; i < n; i++) {
        if (OG_AVCAM[i].addr < lo) lo = OG_AVCAM[i].addr;
        if (OG_AVCAM[i].addr + OG_AVCAM[i].len > hi) hi = OG_AVCAM[i].addr + OG_AVCAM[i].len;
    }
    uint32_t base_off = lo & ~0xfffu;
    uint64_t base_phys = AVCAM_PHYS + base_off;
    size_t span = ((size_t)(hi - base_off) + 0xfff) & ~(size_t)0xfff;
    uint8_t *map = mmap(NULL, span, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)base_phys);
    if (map == MAP_FAILED) { close(fd); return -41; }

    int allnew = 1, allold = 1;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *cur = map + (OG_AVCAM[i].addr - base_off);
        const uint8_t *from = apply ? OG_AVCAM[i].stock : OG_AVCAM[i].patch;
        const uint8_t *to = apply ? OG_AVCAM[i].patch : OG_AVCAM[i].stock;
        if (memcmp(cur, from, OG_AVCAM[i].len)) allold = 0;
        if (memcmp(cur, to, OG_AVCAM[i].len)) allnew = 0;
    }
    if (allnew) { *already = 1; munmap(map, span); close(fd); return 0; }
    if (!allold) { munmap(map, span); close(fd); return -42; }
    *already = 0;

    size_t written = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t *cur = map + (OG_AVCAM[i].addr - base_off);
        const uint8_t *to = apply ? OG_AVCAM[i].patch : OG_AVCAM[i].stock;
        memcpy(cur, to, OG_AVCAM[i].len);
        __sync_synchronize();
        if (memcmp(cur, to, OG_AVCAM[i].len) == 0) written++;
        else break;
    }
    if (written != n) {
        for (size_t j = 0; j < written; j++) {
            uint8_t *cur = map + (OG_AVCAM[j].addr - base_off);
            memcpy(cur, apply ? OG_AVCAM[j].stock : OG_AVCAM[j].patch, OG_AVCAM[j].len);
        }
        __sync_synchronize();
        munmap(map, span);
        close(fd);
        return -43;
    }
    munmap(map, span);
    close(fd);
    return 1;
}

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

static uintptr_t find_libmpr(void)
{
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return 0;
    char line[512];
    uintptr_t base = 0;
    while (fgets(line, sizeof(line), f)) {
        if (!strstr(line, "libmpr.so")) continue;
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

/* data sites live in read-only pages: write through /proc/self/mem (which
 * bypasses page permissions), verify with a direct in-process read.
 * The two trailing entries are code sites: flush icache after writing. */
static int patch_libmpr(int apply, int *already)
{
    uintptr_t base = find_libmpr();
    if (!base) return -50;
    size_t n = sizeof(OG_LIBMPR) / sizeof(OG_LIBMPR[0]);
    int memfd = open("/proc/self/mem", O_RDWR);
    if (memfd < 0) return -51;
    int allnew = 1, allold = 1;
    uint8_t buf[32];
    for (size_t i = 0; i < n; i++) {
        uintptr_t a = base + OG_LIBMPR[i].addr;
        memcpy(buf, (const void *)a, OG_LIBMPR[i].len);
        const uint8_t *from = apply ? OG_LIBMPR[i].stock : OG_LIBMPR[i].patch;
        const uint8_t *to = apply ? OG_LIBMPR[i].patch : OG_LIBMPR[i].stock;
        if (memcmp(buf, from, OG_LIBMPR[i].len)) allold = 0;
        if (memcmp(buf, to, OG_LIBMPR[i].len)) allnew = 0;
    }
    if (allnew) { *already = 1; close(memfd); return 0; }
    if (!allold) { close(memfd); return -52; }
    *already = 0;
    size_t written = 0;
    for (size_t i = 0; i < n; i++) {
        uintptr_t a = base + OG_LIBMPR[i].addr;
        const uint8_t *to = apply ? OG_LIBMPR[i].patch : OG_LIBMPR[i].stock;
        if (pwrite(memfd, to, OG_LIBMPR[i].len, (off_t)a) != (ssize_t)OG_LIBMPR[i].len) break;
        if (i >= n - OG_LIBMPR_NCODE)
            __builtin___clear_cache((char *)a, (char *)(a + OG_LIBMPR[i].len));
        memcpy(buf, (const void *)a, OG_LIBMPR[i].len);
        if (memcmp(buf, to, OG_LIBMPR[i].len)) break;
        written++;
    }
    if (written != n) {
        for (size_t j = 0; j < written; j++) {
            uintptr_t a = base + OG_LIBMPR[j].addr;
            const uint8_t *back = apply ? OG_LIBMPR[j].stock : OG_LIBMPR[j].patch;
            ssize_t wr = pwrite(memfd, back, OG_LIBMPR[j].len, (off_t)a);
            (void)wr;
        }
        close(memfd);
        return -53;
    }
    close(memfd);
    return 1;
}

/* ---------- layer driver: apply order, restore reverse ---------- */
static int og4k_apply(int apply)
{
    static const struct { int bit; const char *name; } order[] = {
        {L_TABLES, "cp_tables"}, {L_RECS, "records"}, {L_OUTSZ, "output"},
        {L_AVCAM, "avcam"}, {L_LIBMPR, "libmpr"}, {L_LCD, "screen"},
    };
    int count = g_screen ? 6 : 5;
    int done_idx[6], ndone = 0;
    for (int k = 0; k < count; k++) {
        int idx = apply ? k : count - 1 - k;
        int bit = order[idx].bit;
        int already = 0, rc = -99;
        switch (bit) {
        case L_TABLES: rc = cp_patch_set(OG_CP_TABLES, sizeof(OG_CP_TABLES) / sizeof(OG_CP_TABLES[0]), apply, &already); break;
        case L_RECS:   rc = patch_records(apply, &already); break;
        case L_OUTSZ:
            if (apply) {
                /* guards describe the surrounding rows and must hold */
                uint8_t gb[16];
                for (size_t gi = 0; gi < sizeof(OG_OUTSZ_GUARDS) / sizeof(OG_OUTSZ_GUARDS[0]); gi++) {
                    if (cp_read(OG_OUTSZ_GUARDS[gi].addr, gb, OG_OUTSZ_GUARDS[gi].len) ||
                        memcmp(gb, OG_OUTSZ_GUARDS[gi].stock, OG_OUTSZ_GUARDS[gi].len)) { rc = -60; goto guarded; }
                }
            }
            rc = cp_patch_set(OG_OUTSZ, 1, apply, &already);
            guarded: break;
        case L_AVCAM:  rc = patch_avcam(apply, &already); break;
        case L_LIBMPR: rc = patch_libmpr(apply, &already); break;
        case L_LCD:    rc = cp_patch_set(OG_LCD, sizeof(OG_LCD) / sizeof(OG_LCD[0]), apply, &already); break;
        }
        if (rc == 0 || rc == 1) { done_idx[ndone++] = idx; continue; }
        vlogf(order[idx].name, rc);
        /* roll back the layers this run completed, in reverse order */
        while (ndone > 0) {
            int ridx = done_idx[--ndone];
            int al = 0;
            switch (order[ridx].bit) {
            case L_TABLES: (void)cp_patch_set(OG_CP_TABLES, sizeof(OG_CP_TABLES) / sizeof(OG_CP_TABLES[0]), !apply, &al); break;
            case L_RECS:   (void)patch_records(!apply, &al); break;
            case L_OUTSZ:  (void)cp_patch_set(OG_OUTSZ, 1, !apply, &al); break;
            case L_AVCAM:  (void)patch_avcam(!apply, &al); break;
            case L_LIBMPR: (void)patch_libmpr(!apply, &al); break;
            case L_LCD:    (void)cp_patch_set(OG_LCD, sizeof(OG_LCD) / sizeof(OG_LCD[0]), !apply, &al); break;
            }
        }
        return rc;
    }
    return 0;
}

/* ---------- HD oversample ---------- */
static int hdos_apply(int apply)
{
    int already = 0;
    int rc = cp_patch_set(HDOS_SITES, 4, apply, &already);
    return rc < 0 ? rc : 0;
}

/* ---------- mutually-exclusive state machine (through stock) ---------- */
static int transition(int to)
{
    if (to == g_mode) return 0;
    if (g_mode == VM_OG4K) { int rc = og4k_apply(0); if (rc) return rc; g_mode = VM_STOCK; }
    else if (g_mode == VM_HDOS) { int rc = hdos_apply(0); if (rc) return rc; g_mode = VM_STOCK; }
    if (to == VM_OG4K) { int rc = og4k_apply(1); if (!rc) g_mode = VM_OG4K; return rc; }
    if (to == VM_HDOS) { int rc = hdos_apply(1); if (!rc) g_mode = VM_HDOS; return rc; }
    return 0;
}

/* ---------- menu ---------- */
static const char *const kModes[] = {"Stock", "4K Open Gate (24/25p)", "HD oversample 50/60p"};

static void on_apply(PilotUiOption *opt, void *user)
{
    (void)user;
    if (g_busy) { opt->action_text = "Busy"; return; }
    g_busy = 1;
    (void)pilot_ui_show_busy("Switching video mode");
    int rc = transition(g_desired);
    (void)pilot_ui_hide_busy();
    g_busy = 0;
    if (rc == 0) {
        if (g_desired == VM_OG4K) {
            opt->action_text = "OG active";
            toast("Open Gate 3:2 - XAVC S 4K 23.98p/25p only");
        } else if (g_desired == VM_HDOS) {
            opt->action_text = "HD OS active";
            toast("HD oversample - 50p/59.94p paths only");
        } else {
            opt->action_text = "Stock active";
            toast("Video mode: stock");
        }
        vlogf("mode switched to", g_desired);
    } else {
        opt->action_text = "Failed; rolled back";
        toast("Video mode switch failed - rolled back");
        vlogf("mode switch failed", rc);
    }
}

static void on_check(PilotUiOption *opt, void *user)
{
    (void)user;
    uint8_t w[4];
    const char *st = "state unknown";
    if (cp_read(OG_OUTSZ[0].addr, w, 4) == 0) {
        if (memcmp(w, OG_OUTSZ[0].patch, 4) == 0) st = "output 2560 rows";
        else if (memcmp(w, OG_OUTSZ[0].stock, 4) == 0) st = "output stock";
        else st = "output mixed";
    }
    uint8_t hd[4];
    if (cp_read(HDOS_SITES[0].addr, hd, 4) == 0) {
        opt->action_text = memcmp(hd, HDOS_SITES[0].patch, 4) == 0 ? "HD-OS patched" : st;
    } else opt->action_text = st;
}

static void on_mode(PilotUiOption *opt, void *user)
{
    (void)user;
    g_desired = opt->value;
}

static void on_screen(PilotUiOption *opt, void *user)
{
    (void)user;
    g_screen = opt->value ? 1 : 0;
}

static PilotUiOption g_opts[] = {
    {.label = "Video mode", .kind = PILOT_UI_OPT_ENUM, .value = 0,
     .choices = kModes, .choice_count = 3, .on_change = on_mode},
    {.label = "3:2 rear screen", .kind = PILOT_UI_OPT_BOOL, .value = 1, .on_change = on_screen},
    {.label = "Apply selected mode", .kind = PILOT_UI_OPT_ACTION, .action_text = "Apply", .on_change = on_apply},
    {.label = "Check output state", .kind = PILOT_UI_OPT_ACTION, .action_text = "Read", .on_change = on_check},
};

__attribute__((visibility("default")))
PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!api || api->abi_version < PILOT_ABI_VERSION || api->struct_size < sizeof(*api))
        return PILOT_STATUS_INVALID_ARGUMENT;
    if (!(api->feature_flags & PILOT_FEATURE_CP_MEMORY) || !api->cp_mem ||
        api->cp_mem->struct_size < sizeof(*api->cp_mem) ||
        !api->cp_mem->read || !api->cp_mem->write)
        return PILOT_STATUS_UNSUPPORTED;
    g_api = api;
    cp = api->cp_mem;
    PilotStatus st = pilot_ui_register_options("opengate.so", g_opts,
                                               sizeof(g_opts) / sizeof(g_opts[0]));
    vlog("ready (RAM-only; XAVC S 4K 23.98p/25p only)");
    return st;
}
