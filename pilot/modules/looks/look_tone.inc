/* FX30 6.01 experimental tone engine. States 4..6 are older Lmat-only packs.
   The tables describe logical bytes, not adjacent DMA padding. */
struct tone_span {
    unsigned addr;
    unsigned short size, matrix_only, offset[4];
};
#include PILOT_TONE_HEADER
enum { TONE_COUNT = sizeof tone_spans / sizeof tone_spans[0] };
_Static_assert(TONE_COUNT == 66 && sizeof tone_bytes == 52292, "FX30 6.01 tone data");
_Static_assert(PILOT_CP_MEM_TRANSFER_MAX >= IO_LIMIT, "CP transport too small");
static unsigned char tone_prev[IO_LIMIT], tone_next[IO_LIMIT];
static const char *const tone_names[] = {
    "Stock", "Full FL2/FL3", "Full Fujifilm", "Full Leica",
    "Matrix FL2/FL3", "Matrix Fujifilm", "Matrix Leica",
    "Mixed Leica Chroma"
};
enum { LEICA_CHROMA_ONLY = 7, TONE_STATES = sizeof tone_names / sizeof tone_names[0] };
static int state_pack(int state)
{
    /* No full pack label for the recovery-only state. */
    if (state == LEICA_CHROMA_ONLY) return CL_ORIGINAL;
    return state > 3 ? state-3 : state;
}

static const unsigned char *tone_value(const struct tone_span *s, int state)
{
    /* FX30 6.01 capture 20261228-193102: only the Chroma map and
       slots 22..27,30 match Leica. Require stock in all 63 other spans. */
    if (state == LEICA_CHROMA_ONLY) {
        int chroma = (s->addr == 0x13285c8 && s->size == 52) ||
                     (s->addr == 0x1328b98 && s->size == 384) ||
                     (s->addr == 0x1328d98 && s->size == 64);
        state = chroma ? CL_LEICA : CL_ORIGINAL;
    }
    if (state > 3) state = s->matrix_only ? state-3 : 0;
    return tone_bytes + s->offset[state];
}

static unsigned tone_window(const struct tone_span *s)
{
    return ((s->addr & 63) + s->size + 63u) & ~63u;
}

static int live_pack(void)
{
    unsigned candidates = (1u << TONE_STATES)-1;
    for (unsigned i=0; i<TONE_COUNT; ++i) {
        const struct tone_span *s = tone_spans+i;
        if (!read_window(NULL, s->addr & ~63u, tone_prev, tone_window(s))) {
            snprintf(detail, sizeof detail, "Read %08X", s->addr);
            return -1;
        }
        for (int p=0; p<TONE_STATES; ++p)
            if ((candidates & (1u<<p)) &&
                memcmp(tone_prev+(s->addr & 63), tone_value(s,p), s->size))
                candidates &= ~(1u<<p);
        if (!candidates) {
            snprintf(detail, sizeof detail, "Mismatch %08X", s->addr);
            return -1;
        }
    }
    for (int p=0; p<TONE_STATES; ++p)
        if (candidates == (1u<<p)) return p;
    strcpy(detail, "Ambiguous Look");
    return -1;
}

struct tone_step { unsigned short index, from, to; };
static struct tone_step tone_undo[2*TONE_COUNT];

static int tone_write(struct tone_step step, int undo)
{
    const struct tone_span *s = tone_spans+step.index;
    unsigned base = s->addr & ~63u, off = s->addr-base, n = tone_window(s);
    const unsigned char *from = tone_value(s, undo ? step.to : step.from);
    const unsigned char *to = tone_value(s, undo ? step.from : step.to);
    if (!read_window(NULL, base, tone_prev, n)) return 0;
    if (undo && !memcmp(tone_prev+off, to, s->size)) return 1;
    if (memcmp(tone_prev+off, from, s->size)) return 0;
    memcpy(tone_next, tone_prev, n);
    memcpy(tone_next+off, to, s->size);
    return replace(NULL, base, tone_prev, tone_next, n);
}

/* Called only under cl_busy. Legacy matrix states are sources, not targets. */
static int tone_select(int pack, int explicit_restore)
{
    if (pack < 0 || pack > 3 || pilot_cl_current() < 0) return -2;
    int old = live_pack();
    if (old < 0 || live_pack() != old) return -1;
    if (old == LEICA_CHROMA_ONLY && (!explicit_restore || pack != CL_ORIGINAL)) {
        strcpy(detail, "Mixed: Restore Original");
        return -1;
    }
    if (old == pack) {
        atomic_store(&current, pack);
        return 0;
    }
    unsigned done = 0;
    for (int phase=0; phase<2; ++phase) {
        int from = phase ? 0 : old, to = phase ? pack : 0;
        if (from == to) continue;
        for (unsigned j=0; j<TONE_COUNT; ++j) {
            unsigned i = phase ? j : TONE_COUNT-1-j;
            const struct tone_span *s = tone_spans+i;
            if (tone_value(s, from) == tone_value(s, to)) continue;
            struct tone_step step = {i, from, to};
            /* A readback failure may follow an actual write. */
            tone_undo[done++] = step;
            if (!tone_write(step, 0)) {
                snprintf(detail, sizeof detail, "Write %08X", s->addr);
                goto rollback;
            }
        }
        if (live_pack() != to || live_pack() != to) {
            snprintf(detail, sizeof detail, "Verify Failed");
            goto rollback;
        }
    }
    atomic_store(&current, pack);
    return 0;
rollback:
    /* Never clear a payload whose live pointer could not be restored. */
    while (done)
        if (!tone_write(tone_undo[--done], 1)) goto uncertain;
    if (live_pack() != old || live_pack() != old) goto uncertain;
    atomic_store(&current, state_pack(old));
    return -1;
uncertain:
    atomic_store(&current, -1);
    strcpy(detail, "Restart Required");
    return -2;
}
