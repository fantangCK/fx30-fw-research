/* FX30 6.01 avdec8k only. No format/aspect or libmpr writes. */
enum { DEC_PAGE = 1, DEC_WORDS = 5 };
_Static_assert(COUNT(pb_sites_dec) == DEC_WORDS-1, "unexpected decoder table");

static int dec_matches(struct pb_ctx *c, volatile u32 *ptr, u32 off, u32 want)
{
    u8 bytes[4];
    if (!pb_kview(c, off, bytes, 4)) return 0;
    u32 seen = *ptr;
    return (seen == want && pb_word(bytes) == want) ||
        fail_at(9, "decoder-readback", off, want, seen != want ? seen : pb_word(bytes));
}

#ifdef RAMFX_DEC_FIXTURE
static int inject_failure;
static void dec_sync(struct pb_ctx *c) { (void)c; }
#else
static void dec_sync(struct pb_ctx *c)
{
    fprintf(stderr, "RAMFX_PB begin decoder cache sync\n");
    for (unsigned i=0; i<COUNT(pb_sites_dec); i++) {
        volatile u8 *a = c->code[DEC_PAGE] + (pb_sites_dec[i].off - pb_pages[DEC_PAGE]);
        __asm__ volatile("dc cvau, %0" :: "r"(a) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    for (unsigned i=0; i<COUNT(pb_sites_dec); i++) {
        volatile u8 *a = c->code[DEC_PAGE] + (pb_sites_dec[i].off - pb_pages[DEC_PAGE]);
        __asm__ volatile("ic ivau, %0" :: "r"(a) : "memory");
    }
    __asm__ volatile("dsb ish\n isb" ::: "memory");
}
#endif

static int dec_change(struct pb_ctx *c, int target)
{
    int state = pb_state(c);
#ifdef RAMFX_PB_EXACT
    if (state>1 || target<0 || target>1) return fail_at(7,"decoder-state",0,1,state)-1;
#endif
    if (state < 0 || state == target) return state;
    struct change { volatile u32 *ptr; u32 off, before, after; } log[DEC_WORDS];
    unsigned done = 0;
    /* Reverse order for Off, including the selection word. */
    for (unsigned k=0; k<DEC_WORDS; k++) {
        unsigned i = target ? k : DEC_WORDS-1-k;
        int data = i == DEC_WORDS-1;
        const struct pb_site *s = data ? NULL : &pb_sites_dec[i];
        u32 off = data ? pb_data[0].off : s->off;
        volatile u8 *addr = data ? c->data + (off-PB_DATA_PAGE) :
            c->code[DEC_PAGE] + (off-pb_pages[DEC_PAGE]);
        u32 stock = pb_word(data ? pb_data[0].stock : s->stock);
        u32 changed = pb_word(data ? pb_data[0].changed : s->changed);
        struct change *w = &log[done];
        *w = (struct change){(volatile u32 *)addr, off, target ? stock : changed,
                             target ? changed : stock};
        if (!dec_matches(c,w->ptr,off,w->before)) goto undo;
        fprintf(stderr, "RAMFX_PB begin decoder write off=%x expected=%x target=%x\n",
                off,w->before,w->after);
        done++;
        *w->ptr = w->after;
#ifdef RAMFX_DEC_FIXTURE
        if (inject_failure == (int)done) {
            fail_at(9,"fixture",off,w->after,-1);
            goto undo;
        }
#endif
        if (!dec_matches(c,w->ptr,off,w->after)) goto undo;
        if (!data && (target ? i==DEC_WORDS-2 : i==0)) dec_sync(c);
    }
    state = pb_state(c);
    if (state == target) return state;
    if (state >= 0) fail_at(9,"final",0,target,state);
undo:
    fprintf(stderr, "RAMFX_PB begin rollback count=%u\n",done);
    int ok = 1;
    while (done) {
        struct change *w = &log[--done];
        if (*w->ptr != w->before) {
            if (!dec_matches(c,w->ptr,w->off,w->after)) { ok=0; continue; }
            *w->ptr = w->before;
        }
        if (!dec_matches(c,w->ptr,w->off,w->before)) ok=0;
        if (!target && done==1) dec_sync(c);
    }
    if (target) dec_sync(c);
    if (pb_state(c) != !target || !ok) {
        fail_at(10,"rollback",0,!target,-1);
        strcpy(pb_reason,"PB-E10 Cold boot required");
        return -2;
    }
    return -1;
}
