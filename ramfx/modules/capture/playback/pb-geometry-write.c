/* Only reachable through the explicit compatibility test menu. */
static volatile u32 *geometry_ptr(struct pb_ctx *c,unsigned i)
{
    u32 off=exact_words[i].off;
    unsigned p=exact_page(off);
    return (volatile u32 *)(c->code[p]+(off-pb_pages[p]));
}
static u32 geometry_value(unsigned i, int mode)
{
    u32 off=exact_words[i].off;
    unsigned p=exact_page(off);
    return mode==2 ? exact_words[i].value : pb_word(pb_guards[p]+(off-pb_pages[p]));
}
static void geometry_sync(struct pb_ctx *c)
{
#ifndef RAMFX_DEC_FIXTURE
    for (unsigned i=0;i<COUNT(exact_words);i++)
        __asm__ volatile("dc cvau, %0" :: "r"(geometry_ptr(c,i)) : "memory");
    __asm__ volatile("dsb ish" ::: "memory");
    for (unsigned i=0;i<COUNT(exact_words);i++)
        __asm__ volatile("ic ivau, %0" :: "r"(geometry_ptr(c,i)) : "memory");
    __asm__ volatile("dsb ish\n isb" ::: "memory");
#else
    (void)c;
#endif
}

static int geometry_change(struct pb_ctx *c,int source,int target)
{
    const unsigned n=COUNT(exact_words);
    unsigned done=0;
    int ok=1;
    if (!((source==1 && target==2) || (source==2 && target==1)) ||
        pb_state(c)!=source) return fail_at(7,"geometry-state",0,source,target)-1;
    MENU_LOG("RAMFX_PB geometry begin source=%d target=%d words=%u\n",source,target,n);
    /* Install the entry last and restore it first. Never touch decoder/data. */
    while (done<n) {
        unsigned i=target==2 ? n-1-done : done;
        volatile u32 *ptr=geometry_ptr(c,i);
        u32 off=exact_words[i].off, want=geometry_value(i,target);
        if (!dec_matches(c,ptr,off,geometry_value(i,source))) goto undo;
        done++;
        *ptr=want;
#ifdef RAMFX_DEC_FIXTURE
        if ((int)done==inject_failure) {
            fail_at(9,"geometry-fixture",off,want,-1);
            goto undo;
        }
#endif
        if (!dec_matches(c,ptr,off,want)) goto undo;
    }
    geometry_sync(c);
    int result=pb_state(c);
    if (result==target) return result;
    if (result>=0) fail_at(9,"geometry-final",0,target,result);
undo:
    MENU_LOG("RAMFX_PB geometry rollback count=%u\n",done);
    while (done) {
        --done;
        unsigned i=target==2 ? n-1-done : done;
        volatile u32 *ptr=geometry_ptr(c,i);
        u32 off=exact_words[i].off, old=geometry_value(i,source);
        if (*ptr!=old) {
            if (!dec_matches(c,ptr,off,geometry_value(i,target))) { ok=0; continue; }
            *ptr=old;
        }
        if (!dec_matches(c,ptr,off,old)) ok=0;
    }
    geometry_sync(c);
    if (pb_state(c)!=source || !ok) {
        strcpy(pb_reason,PB_RESTART("PB-E10 Cold boot required"));
        return -2;
    }
    return -1;
}

