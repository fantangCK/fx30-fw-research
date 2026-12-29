/* Stage the target bank before switching. A hidden frame rate or quality row
 * must never be the first tuple seen by the active 5760-wide encoder. */
static int og57_select(unsigned fmt,unsigned region)
{
    if (fmt>9 || !(og57_codecs(region)&(1u<<fmt)) || region!=native_saved.region ||
        !rec_movie_context() || recovery57) return 0;
    unsigned old=og_fmt, fps=region ? 3 : 4;
    const struct bank *rate=rate_banks[fmt-6], *quality=quality_banks[fmt-6][fps];
    unsigned prev_fps=fx_get(rate->get)(), prev_q=fx_get(quality->get)();
    if (!bank_item(rate,prev_fps) || !bank_item(quality,prev_q)) return 0;
    unsigned q=fmt==6 ? og57_hs_target(prev_q) : prev_q;
    if (!og57_quality(quality,q)) return 0;
    if (prev_q!=q) fx_set(quality->set)(q);
    if (fx_get(quality->get)()!=q) goto undo;
    if (prev_fps!=fps) fx_set(rate->set)(fps);
    if (fx_get(rate->get)()!=fps || fx_get(quality->get)()!=q ||
        fx_get(FX_FMT_GET)()!=old || !rec_movie_context()) goto undo;
    orig_fmt_set(fmt);
    if (fx_get(FX_FMT_GET)()==fmt && fx_get(rate->get)()==fps &&
        fx_get(quality->get)()==q && fx_region()==region && rec_movie_context()) {
        og_fmt=fmt;
        return 1;
    }
undo:
    if (fx_get(FX_FMT_GET)()==fmt) orig_fmt_set(old);
    if (fx_get(FX_FMT_GET)()==old) {
        if (fx_get(rate->get)()==fps && fps!=prev_fps) fx_set(rate->set)(prev_fps);
        if (fx_get(quality->get)()==q && q!=prev_q) fx_set(quality->set)(prev_q);
    }
    if (fx_get(FX_FMT_GET)()!=old || fx_get(rate->get)()!=prev_fps || fx_get(quality->get)()!=prev_q) {
        recovery57=1;
        vlog("5.7K codec rollback incomplete; use Still recovery");
    }
    return 0;
}
