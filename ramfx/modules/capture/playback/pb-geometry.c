/* Explicit second stage. Keep decoder-only and compatibility states distinct. */
#include "pb-exact.h"
static unsigned exact_page(u32 off) { return off < pb_pages[1] ? 0 : 2; }

static int exact_check(struct pb_ctx *c, unsigned p, unsigned *changed)
{
    u8 buf[AD_PAGE];
    u32 base = pb_pages[p];
    if (!pb_kview(c,base,buf,AD_PAGE)) return 0;
    for (unsigned j=0;j<AD_PAGE;j++)
        if (buf[j]!=c->code[p][j])
            return fail_at(3,"page-map",base+j,buf[j],c->code[p][j]);
    for (unsigned i=0;i<COUNT(exact_words);i++) {
        u32 off=exact_words[i].off;
        if (exact_page(off)!=p) continue;
        if ((off&3) || off-base>AD_PAGE-4 || (i && exact_words[i-1].off>=off))
            return fail_at(1,"geometry-table",off,base,off);
        u32 j=off-base;
        if (pb_word(buf+j)==exact_words[i].value) {
            (*changed)++;
            memcpy(buf+j,pb_guards[p]+j,4);
        }
    }
    for (unsigned j=0;j<AD_PAGE;j++)
        if (buf[j]!=pb_guards[p][j])
            return fail_at(4,"geometry-guard",base+j,pb_guards[p][j],buf[j]);
    return 1;
}

