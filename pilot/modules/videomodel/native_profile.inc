/* Only the mode owner, under g_state_lock and with native hooks removed.
 * Snapshot the active Sony tuple, not all inactive per-codec preferences. */
static struct rec_state native_saved;
static _Atomic int native_pending;
static int native_keep_4k;

static int hs50_color_risk(const struct rec_state *s)
{
    return s->region==1 && s->fmt==6 && s->fps==1 && s->quality==8;
}

static int hs50_blocked(const struct rec_state *s)
{
#if PILOT_OG_HS200_LAB
    return hs50_color_risk(s) && !og_quality(rec_bank(s,2),s->quality);
#else
    return hs50_color_risk(s);
#endif
}

/* Only a committed 4K entry that left Sony's bank untouched can keep a
 * later user selection. Never adopt settings from a failed conversion. */
static void native_commit_4k(const struct rec_state *target)
{
    native_keep_4k=native_pending && same_record(&native_saved,target);
}

static int native_set(struct rec_state *s,int field,unsigned value)
{
    if (rec_value(s,field)==value) return 1;
    const struct bank *b=rec_bank(s,field);
    struct rec_state before,after;
    if (!b || !selectable(b,value) || !rec_snapshot(&before) || !same_record(s,&before)) return 0;
    fx_set(b->set)(value);
    if (!rec_snapshot(&after) || after.region!=s->region || rec_bank(&after,field)!=b ||
        rec_value(&after,field)!=value || (field==2 && after.fps!=s->fps)) return 0;
    *s=after;
    return 1;
}

static int native_restore(void)
{
    if (!native_pending) return 0;
    struct rec_state s,check;
    if (g_mode!=VM_STOCK || !rec_snapshot(&s) || s.region!=native_saved.region ||
        !rec_snapshot(&check) || !same_record(&s,&check)) return -92;
    if (native_keep_4k && !hs50_blocked(&s) && og_rate(s.fmt,s.region,s.fps) &&
        og_quality(rec_bank(&s,2),s.quality)) {
        native_pending=0;
        return 0;
    }
    native_keep_4k=0;
    for (int i=0;i<3;i++)
        if (!native_set(&s,i,rec_value(&native_saved,i))) return -92;
    if (!rec_snapshot(&s) || !same_record(&s,&native_saved)) return -92;
    native_pending=0;
    return 0;
}

/* Prepare the Sony tuple required by the 5.7K profile while still in the
 * stock pipeline. PAL uses XAVC S 4K 25p; NTSC uses S or opt-in HS 23.98p.
 * The previous tuple is retained for an explicit Standard restore. */
static int __attribute__((unused)) native_prepare_57(void)
{
    struct rec_state s;
    if (native_pending || g_mode!=VM_STOCK ||
        !rec_snapshot(&s) || !rec_snapshot(&native_saved) ||
        !same_record(&s,&native_saved)) return -92;
    native_keep_4k=0;
    native_pending=1;
    unsigned target_fmt=7u;
#if PILOT_OG57_HS_LAB
    /* FX30 6.01 Patch Kit 709800d5: HS only in the NTSC 24P state.
     * Preserve the active HS bank; never synthesize a PAL HS25 row. */
    if (s.region==0 && s.fmt==6) target_fmt=6u;
#endif
    if (!native_set(&s,0,target_fmt)) goto fail;
    if (!native_set(&s,1,s.region ? 3u : 4u)) goto fail;
    const struct bank *b=rec_bank(&s,2);
    if (b!=(target_fmt==6 ? &bank_hs24 : s.region ? &bank_s25 : &bank_s24)) goto fail;
    if (!og_quality(b,s.quality)) {
        int found=-1;
        for (size_t i=0;i<REC_LEN(b->row);i++) {
            unsigned v=b->row[i].value;
            if (bank_item(b,v) && og_quality(b,v)) { found=(int)v; break; }
        }
        if (found<0 || !native_set(&s,2,(unsigned)found)) goto fail;
    }
    struct rec_state check;
    if (!rec_snapshot(&check) || !same_record(&check,&s) || s.region!=native_saved.region || s.fmt!=target_fmt ||
        s.fps!=(s.region ? 3u : 4u) ||
        !og_quality(rec_bank(&s,2),s.quality)) goto fail;
    return 0;
fail:
    if (native_restore()) {
        return -92;
    }
    return -91;
}

static int native_begin(int mode)
{
    struct rec_state s;
    if (native_pending || g_mode!=VM_STOCK || (mode!=VM_OG4K && mode!=VM_HDOS)) return -92;
    if (!rec_snapshot(&s) || !rec_snapshot(&native_saved) || !same_record(&s,&native_saved)) return -90;
    if (mode==VM_OG4K && hs50_blocked(&s)) return -97;
    native_keep_4k=0;
    native_pending=1;
    int hd=mode==VM_HDOS;
    unsigned fmt=hd ? 8 : (s.fmt==6 || s.fmt==7 || s.fmt==9 ? s.fmt : 7);
    if (!native_set(&s,0,fmt)) return -91;
    /* Keep a compatible target bank, otherwise choose 25/23.98. PAL HS
     * has no 25p bank. Do not synthesize an unavailable Sony row. */
    if (!(hd ? os_rate_ok(s.region,s.fps) : og_rate(fmt,s.region,s.fps))) {
        unsigned fps=s.region ? (fmt==6 ? 1 : 3) : 4;
        if (!native_set(&s,1,fps)) return -91;
    }
    if (!hd && hs50_blocked(&s)) return -97;
    const struct bank *b=rec_bank(&s,2);
    if (!b) return -91;
    if (!hd && !og_quality(b,s.quality)) {
        if (fmt!=6) return -91;
        unsigned q=s.region ? 21 : (s.quality==16 ? 17 : 24);
        if (!og_quality(b,q) || !native_set(&s,2,q)) return -91;
    }
    struct rec_state check;
    return rec_snapshot(&check) && same_record(&s,&check) ? 0 : -91;
}

