#ifdef RAMFX_LOOK_TONE
/* FX30 6.01 experimental tone engine. States 4..6 are older Lmat-only packs.
   The tables describe logical bytes, not adjacent DMA padding. */
struct tone_span {
    unsigned addr;
    unsigned short size, matrix_only, offset[4];
};
#include "look-engine-data.h"
enum { TONE_COUNT = sizeof tone_spans / sizeof tone_spans[0] };
struct tone_io {
    void *ctx;
    int (*read)(void *, unsigned, unsigned char *, unsigned);
    int (*replace)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned);
};
static unsigned char tone_prev[1024], tone_next[1024];
static char tone_message[32];
#ifdef RAMFX_LOOK_SWAP
enum { TONE_STATES = 8 };
#else
enum { TONE_STATES = 7 };
#endif

static const unsigned char *tone_value(const struct tone_span *s, int state)
{
#ifdef RAMFX_LOOK_SWAP
    if (state == 7) {
        /* Use the existing seven-slot map only. Leave factory matrices,
           gamma, chroma, descriptors and mode selectors at stock. */
        if (s->addr == INDEX + 30) return tone_bytes + s->offset[2];
        if (s->matrix_only && s->addr >= GRID + 22*STRIDE &&
            s->addr <= GRID + 28*STRIDE && s->size == MATRIX)
            return (const unsigned char *)rb_swap;
        state = 0;
    }
#endif
    if (state > 3) state = s->matrix_only ? state-3 : 0;
    return tone_bytes + s->offset[state];
}

static unsigned tone_window(const struct tone_span *s)
{
    return ((s->addr & 63) + s->size + 63u) & ~63u;
}

static int tone_detect(struct tone_io *io)
{
    unsigned candidates = (1u << TONE_STATES)-1;
    for (unsigned i=0; i<TONE_COUNT; ++i) {
        const struct tone_span *s = tone_spans+i;
        if (!io->read(io->ctx, s->addr & ~63u, tone_prev, tone_window(s))) {
            snprintf(tone_message, sizeof tone_message, "Read %08X", s->addr);
            return -1;
        }
        for (int p=0; p<TONE_STATES; ++p)
            if ((candidates & (1u<<p)) &&
                memcmp(tone_prev+(s->addr & 63), tone_value(s,p), s->size))
                candidates &= ~(1u<<p);
        if (!candidates) {
            snprintf(tone_message, sizeof tone_message, "Mismatch %08X", s->addr);
            return -1;
        }
    }
    for (int p=0; p<TONE_STATES; ++p)
        if (candidates == (1u<<p)) return p;
    strcpy(tone_message, "Ambiguous Look");
    return -1;
}

struct tone_step { unsigned short index, from, to; };
static struct tone_step tone_undo[2*TONE_COUNT];

static int tone_write(struct tone_io *io, struct tone_step step, int undo)
{
    const struct tone_span *s = tone_spans+step.index;
    unsigned base = s->addr & ~63u, off = s->addr-base, n = tone_window(s);
    const unsigned char *from = tone_value(s, undo ? step.to : step.from);
    const unsigned char *to = tone_value(s, undo ? step.from : step.to);
    if (!io->read(io->ctx, base, tone_prev, n)) return 0;
    if (undo && !memcmp(tone_prev+off, to, s->size)) return 1;
    if (memcmp(tone_prev+off, from, s->size)) return 0;
    memcpy(tone_next, tone_prev, n);
    memcpy(tone_next+off, to, s->size);
    return io->replace(io->ctx, base, tone_prev, tone_next, n);
}

static int tone_select(struct tone_io *io, int pack)
{
    if (pack < -1 || (pack > 3 && !(TONE_STATES == 8 && pack == 7)) ||
        ramfx_cl_current() < 0) return -2;
    int old = tone_detect(io);
    if (old < 0) return -1;
    if (pack == -1) {
        static const char *const states[] = {"Stock", "Full FL2/FL3", "Full Fujifilm",
            "Full Leica", "Matrix FL2/FL3", "Matrix Fujifilm", "Matrix Leica"
#ifdef RAMFX_LOOK_SWAP
            , "RB Swap"
#endif
        };
        snprintf(tone_message, sizeof tone_message, "%s", states[old]);
        return 0;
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
            if (!tone_write(io, step, 0)) {
                snprintf(tone_message, sizeof tone_message, "Write %08X", s->addr);
                goto rollback;
            }
        }
        if (tone_detect(io) != to) {
            snprintf(tone_message, sizeof tone_message, "Verify Failed");
            goto rollback;
        }
    }
    atomic_store(&current, pack);
    return 0;
rollback:
    /* Never clear a payload whose live pointer could not be restored. */
    while (done)
        if (!tone_write(io, tone_undo[--done], 1)) goto uncertain;
    if (tone_detect(io) != old) goto uncertain;
    atomic_store(&current, old <= 3 || old == 7 ? old : 0);
    return -1;
uncertain:
    atomic_store(&current, -1);
    strcpy(tone_message, "Restart Required");
    return -2;
}

int ramfx_tone_transaction(void *ctx, int pack,
    int (*read)(void *, unsigned, unsigned char *, unsigned),
    int (*replace)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned))
{
    struct tone_io io = {ctx, read, replace};
    strcpy(tone_message, "Check Failed");
    int rc = tone_select(&io, pack);
    failure = tone_message;
    return rc;
}


#endif
