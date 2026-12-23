/* SPDX-License-Identifier: GPL-3.0-only */
/* Adapted from ArcaneLantern fx30-open-gate-test contrib/fx30-6.01-1080p-oversample. */
#include "og-output-sites.h"
#include "og4-screen.inc"
#define COUNT(a) (sizeof(a)/sizeof(*(a)))
struct plan {
    const unsigned *pages;
    const struct site *sites;
    const struct guard *checks;
    unsigned np,ns,ng;
};
#define PLAN(x) {x##site_pages,x##expected_sites,x##guards,COUNT(x##site_pages),COUNT(x##expected_sites),COUNT(x##guards)}
static const struct plan output_plan=PLAN(),screen_plan=PLAN(preview_);
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>

typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned char u8;
enum { PAGE = 4096, LIMIT = 64, OPENAT = 56, CLOSE = 57, WRITE = 64,
       GETEUID = 175, MUNMAP = 215, MMAP = 222 };
typedef u64 (*alloc_fn)(u32, u32 *);
typedef u64 (*release_fn)(u32);
typedef u32 (*dma_fn)(u32, u64, u64, u32);
static dma_fn transfer;
static void barrier(void) { __asm__ volatile("dsb sy" ::: "memory"); }
struct output { const struct plan *plan; };
static void text(struct output *o,const char *msg){
    fprintf(stderr,"OG %s %s",o->plan==&output_plan?"L16":"S16",msg);
}
static void note(struct output *o,const char *msg,unsigned p,const char *tail){
    fprintf(stderr,"OG %s%#x%s",msg,o->plan->pages[p],tail);
}

struct dma { u64 phys; volatile u8 *buf; };
static __attribute__((noinline)) int read_page(struct dma *d, u32 page, u8 *capture, const u8 *compare)
{
    /* Complement every expected byte to catch silent short/no-op DMA. */
    for (unsigned i = 0; i < PAGE; ++i) d->buf[i] = compare ? (u8)~compare[i] : 0xa5;
    barrier();
    u32 rc = transfer(0, page, d->phys, PAGE);
    barrier();
    if (rc) return 0;
    for (unsigned i = 0; i < PAGE; ++i) {
        u8 b = d->buf[i];
        if (compare && b != compare[i]) return 0;
        if (capture) capture[i] = b;
    }
    return 1;
}
static __attribute__((noinline)) int write_page(struct dma *d, u32 page, const u8 *image)
{
    for (unsigned i = 0; i < PAGE; ++i) d->buf[i] = image[i];
    barrier();
    u32 rc = transfer(1, d->phys, page, PAGE);
    barrier();
    return rc == 0;
}

static int validate(struct output *o, const struct site *s, unsigned n)
{
    u32 unique[LIMIT];
    unsigned np = 0;
    for (unsigned i = 0; i < n; ++i) {
        u32 a = s[i].addr & ~(u32)(PAGE - 1);
        unsigned j = 0;
        while (j < np && a != unique[j]) ++j;
        if (j == np) {
            if (np == LIMIT) {
                text(o, "!! more than 64 unique CP pages; nothing is written\nNOT DONE: page limit\n");
                return 0;
            }
            unique[np++] = a;
        }
    }
    if (np > 4 || np != o->plan->np || n != o->plan->ns) goto invalid;
    for (unsigned i = 0; i < n; ++i) {
        if (s[i].page >= o->plan->np || (s[i].addr & 1) ||
            (s[i].addr & ~(u32)(PAGE - 1)) != o->plan->pages[s[i].page]) goto invalid;
        for (unsigned j = 0; j < i; ++j) if (s[i].addr == s[j].addr) goto invalid;
    }
    return 1;
invalid:
    text(o, "!! invalid site metadata; nothing is written\nNOT DONE: invalid patch plan\n");
    return 0;
}

#include <string.h>
#include "og-l16.inc"
#include "og-l57.inc"
static u8 before[4][PAGE], expected[4][PAGE];
static int transact(struct output *o, struct dma *d, const struct site *s, int apply)
{
    if(o->plan==&output_plan){
        extern int ramfx_og57_selected(void);
        return ramfx_og57_selected()?l57_run(d,apply):l16_run(d,apply);
    }
    int stock = 1, target = 1;
    unsigned touched = 0, written[4];
    for (unsigned p = 0; p < o->plan->np; ++p) {
        if (!read_page(d, o->plan->pages[p], before[p], 0) || !read_page(d, o->plan->pages[p], 0, before[p])) {
            note(o, "!! DMA precheck failed at ", p, "; nothing is written\n");
            text(o, "NOT DONE: precheck failed\n");
            return -1;
        }
        for (unsigned i = 0; i < PAGE; ++i) expected[p][i] = before[p][i];
    }
    for (unsigned j = 0; j < o->plan->ng; ++j) {
        const struct guard *g = &o->plan->checks[j];
        for (unsigned i=0; i<g->count; ++i)
            if (before[g->page][g->pos+i] != g->stock[i]) {
                text(o, "guard mismatch; nothing written\n");
                return -2;
            }
    }
    for (unsigned j = 0; j < o->plan->ns; ++j) for (unsigned i = 0; i < 4; ++i) {
        unsigned offset = (s[j].addr & (PAGE - 1)) + i;
        u8 b = before[s[j].page][offset];
        stock &= b == s[j].stock[i]; target &= b == s[j].target[i];
        expected[s[j].page][offset] = apply ? s[j].target[i] : s[j].stock[i];
    }
    if (!stock && !target) {
        text(o, "!! mixed or unexpected site bytes; nothing is written\nNOT DONE: global precheck refused\n");
        return -2;
    }
    if (apply == 2 || apply == 3) return (apply == 3 ? target : stock) ? 0 : -1;
    if (apply ? target : stock) {
        text(o, apply ? "NOTHING TO DO: every site already holds the target bytes\n" :
                        "NOTHING TO DO: every site already holds the stock bytes\n");
        return 0;
    }
    for (unsigned p = 0; p < o->plan->np; ++p) {
        if (!read_page(d, o->plan->pages[p], 0, before[p])) {
            note(o, "!! pre-write page comparison failed at ", p, touched ? "\n" : "; nothing is written\n");
            goto undo;
        }
        /* A failed DMA may have written part of this page. */
        unsigned different=0;
        for (unsigned i=0;i<PAGE;++i) different |= before[p][i] != expected[p][i];
        if (!different) continue;
        written[touched++] = p;
        if (!write_page(d, o->plan->pages[p], expected[p])) {
            note(o, "!! DMA write failed at ", p, "\n");
            goto undo;
        }
        if (!read_page(d, o->plan->pages[p], 0, expected[p])) {
            note(o, "!! full-page readback failed at ", p, "\n");
            goto undo;
        }
    }
    text(o, apply ? "DONE: every site holds the target bytes; full pages verified\n" :
                    "DONE: every site holds the stock bytes; full pages verified\n");
    return 0;
undo:;
    int incomplete = 0;
    unsigned count = touched;
    while (touched) {
        unsigned p = written[--touched];
        /* Restore the verified entry state, even for a failed putback. */
        int wrote = write_page(d, o->plan->pages[p], before[p]);
        int verified = read_page(d, o->plan->pages[p], 0, before[p]);
        if (!wrote || !verified) {
            incomplete = 1;
            note(o, "!! UNDO INCOMPLETE at ", p, "\n");
        }
    }
    text(o, incomplete ? "NOT DONE: battery pull required\n" : count ?
            "NOT DONE: original pages restored and verified\n" : "NOT DONE: no CP write attempted\n");
    return incomplete ? -2 : -1;
}

/* Called only from the native menu UI thread. No constructor, flash or
   service result file. Use the camera's already loaded DMA implementation. */
int sensor(struct dma *,int);
int select_matrix(struct dma *d, int pack);
static int cp_session_body(int apply,const struct plan *plan, int (*probe)(struct dma *))
{
    struct output o = {plan};
    int rc = -1;
    if (plan && !validate(&o, plan->sites, plan->ns))
        return -1;

    void *lib = dlopen("libsencore.so", RTLD_LAZY | RTLD_NOLOAD);
    void *lookup = lib ? lib : RTLD_DEFAULT;
    alloc_fn alloc = (alloc_fn)dlsym(lookup, "_Z9dmm_allocjPj");
    release_fn release = (release_fn)dlsym(lookup, "_Z8dmm_freej");
    transfer = (dma_fn)dlsym(lookup, "sen_dma_transfer");
    if (!alloc || !release || !transfer)
        goto done;
    u32 h = 0;
    u64 phys = alloc(PAGE, &h);
    if (!phys)
        goto done;
    if (!(phys & 63) && phys >= 0x400000000UL && phys <= 0x500000000UL - PAGE) {
        int fd = open("/dev/mem", O_RDWR | O_SYNC);
        if (fd >= 0) {
            u64 lead = phys & (PAGE - 1);
            size_t len = (lead + PAGE + PAGE - 1) & ~(u64)(PAGE - 1);
            void *map = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)(phys - lead));
            if (map != MAP_FAILED) {
                struct dma d = {phys, (volatile u8 *)map + lead};
                if (probe) rc = probe(&d);
                else if (!plan) rc = select_matrix(&d, apply);
                else if (apply >= 4) rc = sensor(&d, apply-4);
                else rc = transact(&o, &d, plan->sites, apply);
                munmap(map, len);
            }
            close(fd);
        }
    }
    release(h);
done:
    if (lib)
        dlclose(lib);
    return rc;
}

static int run_cp_session(int apply,const struct plan *plan, int (*probe)(struct dma *))
{
#ifdef RAMFX_SENSOR_TRACE
    /* transfer is shared. Never block a menu callback behind the sampler. */
    static unsigned char busy;
    if (__atomic_test_and_set(&busy, __ATOMIC_ACQUIRE)) return -1;
#endif
    int rc = cp_session_body(apply, plan, probe);
#ifdef RAMFX_SENSOR_TRACE
    __atomic_clear(&busy, __ATOMIC_RELEASE);
#endif
    return rc;
}

static int run_cp(int apply,const struct plan *plan)
{
    return run_cp_session(apply, plan, NULL);
}

int ramfx_og_output_cp(int op){if(op<4)l16_detail="L16 setup";return run_cp(op,&output_plan);}
int ramfx_og_preview_cp(int op){return run_cp(op,&screen_plan);}
