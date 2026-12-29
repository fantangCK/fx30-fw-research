/* Sony recording settings share the video module's mode lock. No CP access. */
#include "../common/fx30_abi.h"
struct bank_row { uint32_t va, value, show, inhibit; };
struct bank {
    uint32_t parent, pid, rows, count, get, set, inhibit;
    struct bank_row row[7];
};
#include "record_banks.h"
#include "og57_profile.h"
#define REC_LEN(a) (sizeof(a) / sizeof((a)[0]))
static const struct bank *const rate_banks[] = {
    &bank_fps_hs, &bank_fps_s, &bank_fps_hd, &bank_fps_si, &bank_fps_sihd, &bank_fps_dci
};
/* Native rate IDs: 59.94, 50, 29.97, 25, 23.98, 119.88, 100, DCI 24. */
static const struct bank *const quality_banks[6][8] = {
    {&bank_hs50,&bank_hs50,NULL,NULL,&bank_hs24},
    {&bank_s50,&bank_s50,&bank_s25,&bank_s25,&bank_s24},
    {&bank_hd50,&bank_hd50,&bank_hd25,&bank_hd25,&bank_hd24},
    {&bank_si60,&bank_si50,&bank_si30,&bank_si25,&bank_si24},
    {&bank_sihd60,&bank_sihd50,&bank_sihd30,&bank_sihd25,&bank_sihd24},
    {&bank_dci60,&bank_dci50,&bank_dci30,&bank_dci25,&bank_dci2398,NULL,NULL,&bank_dci24}
};
static const char *const formats[] = {"XAVC HS 4K","XAVC S 4K","XAVC S HD","XAVC S-I 4K","XAVC S-I HD","XAVC S-I DCI"};
static const char *const rates[] = {"59.94p","50p","29.97p","25p","23.98p","119.88p","100p","24.00p"};
static const char *const qualities[] = {
    [0]="600M 422 10bit", [1]="500M 422 10bit", [3]="300M 422 10bit",
    [5]="250M 422 10bit", [6]="240M 422 10bit", [7]="222M 422 10bit",
    [8]="200M 422 10bit", [11]="185M 422 10bit", [12]="150M 420 10bit",
    [13]="150M 420 8bit", [14]="140M 422 10bit", [15]="111M 422 10bit",
    [16]="100M 422 10bit", [17]="100M 420 10bit", [18]="100M 420 8bit",
    [19]="93M 422 10bit", [20]="89M 422 10bit", [21]="75M 420 10bit",
    [22]="60M 420 8bit", [23]="50M 422 10bit", [24]="50M 420 10bit",
    [25]="50M 420 8bit", [26]="45M 420 10bit", [27]="30M 420 10bit",
    [28]="25M 420 8bit", [29]="16M 420 8bit"
};
static int region_rate(unsigned region, unsigned rate)
{
    static const unsigned masks[] = {0xb5u, 0xcau};
    return region < 2 && rate < 8 && (masks[region] & (1u << rate));
}
static int os_rate_ok(unsigned region, unsigned fps)
{
    return fps <= 4 && region_rate(region,fps);
}
static int rec_equal(uintptr_t addr, uint64_t expected, size_t len)
{
    uint64_t x = 0;
    return g_api->memory_read(addr, &x, len) == PILOT_STATUS_OK && x == expected;
}
static int valid_bank(const struct bank *b)
{
    if (!b) return 0;
    uintptr_t p = g_appfw + b->parent;
    return rec_equal(p+0x64,b->pid,4) && rec_equal(p+0x54,b->count,4) &&
           rec_equal(p+0x58,g_appfw+b->rows,8) && rec_equal(p+0x78,g_appfw+b->get,8) &&
           rec_equal(p+0x80,g_appfw+b->set,8) && rec_equal(p+0xa8,g_appfw+b->inhibit,8);
}
static const struct bank_row *bank_item(const struct bank *b, unsigned value)
{
    if (b) for (size_t i=0; i<REC_LEN(b->row) && b->row[i].va; ++i)
        if (b->row[i].value == value) return b->row+i;
    return NULL;
}
static int selectable(const struct bank *b, unsigned value)
{
    const struct bank_row *r = bank_item(b,value);
    if (!r || !valid_bank(b)) return 0;
    uintptr_t a = g_appfw + r->va;
    return rec_equal(a+0x40,value,4) && rec_equal(a+0x44,b->pid,4) &&
           rec_equal(a+0x22,1,1) && rec_equal(a+0x38,g_appfw+r->show,8) &&
           rec_equal(a+0x78,g_appfw+r->inhibit,8) && fx_get(r->show)() &&
           !fx_get(b->inhibit)() && !fx_get(r->inhibit)();
}
struct rec_state { unsigned region, fmt, fps, quality; };
static const struct bank *rec_bank(const struct rec_state *s, int field)
{
    if (s->fmt < 6 || s->fmt > 11 || !region_rate(s->region,s->fps)) return NULL;
    if (field == 0) return &bank_format;
    if (field == 1) return rate_banks[s->fmt-6];
    return quality_banks[s->fmt-6][s->fps];
}
static int rec_movie_proxy(unsigned expected)
{
    const volatile uint32_t *mode = fx_ptr(0x293c9e4)();
    const volatile uint32_t *expo = fx_ptr(FX_EXPO_SMS_PTR)();
    return mode && *mode == 1 && expo && *expo != 2 && expected<=1 && fx_get(FX_PROXY_GET)() == expected;
}
static int rec_movie_context(void) { return rec_movie_proxy(1); }
static int rec_snapshot_proxy(struct rec_state *s,unsigned expected)
{
    static const struct fx_anchor anchors[] = {
        {0x293c9e4,0xd3084db6}, {FX_REGION_PTR,0x70c96c7e},
        {FX_EXPO_SMS_PTR,0xa8e1c498}, {FX_PROXY_GET,0xf07ef65c}, {FX_FMT_GET,0x7e6ae19f}
    };
    if (!g_appfw) g_appfw = find_so_base("appFw.so");
    if (!fx_check_anchors(g_api,g_appfw,anchors,REC_LEN(anchors)) ||
        !rec_movie_proxy(expected) || !valid_bank(&bank_format)) return 0;
    s->region = fx_region();
    s->fmt = fx_get(FX_FMT_GET)();
    if (s->region > 1 || s->fmt < 6 || s->fmt > 11) return 0;
    const struct bank *b = rate_banks[s->fmt-6];
    if (!valid_bank(b)) return 0;
    s->fps = fx_get(b->get)();
    if (!bank_item(b,s->fps) || !region_rate(s->region,s->fps)) return 0;
    if (g_mode == VM_HDOS && (s->fmt != 8 || !os_rate_ok(s->region,s->fps))) return 0;
    b = rec_bank(s,2);
    s->quality = UINT32_MAX;
    if (b) {
        if (!valid_bank(b)) return 0;
        s->quality = fx_get(b->get)();
        if (!bank_item(b,s->quality)) return 0;
    }
    return 1;
}
static int rec_snapshot(struct rec_state *s) { return rec_snapshot_proxy(s,1); }
static int rec_context(void) { return !og4_fault && !g_busy && g_mode!=VM_OG4K && rec_movie_context(); }
static int rec_read(struct rec_state *s) { return !og4_fault && !g_busy && g_mode!=VM_OG4K && rec_snapshot(s); }
static unsigned rec_value(const struct rec_state *s, int field)
{
    return field == 0 ? s->fmt : field == 1 ? s->fps : s->quality;
}
static int same_record(const struct rec_state *a, const struct rec_state *b)
{
    return a->region == b->region && a->fmt == b->fmt && a->fps == b->fps && a->quality == b->quality;
}
static int allowed_change(const struct rec_state *s, int field, unsigned value, int mode)
{
    if (mode != VM_STOCK && !(mode == VM_HDOS && field == 2 && s->fmt == 8 && os_rate_ok(s->region,s->fps))) return 0;
    return (field != 1 || region_rate(s->region,value)) && bank_item(rec_bank(s,field),value);
}
static const char *rec_change(const struct rec_state *s, int field, unsigned value)
{
    const struct bank *b = rec_bank(s,field);
    unsigned old = rec_value(s,field);
    if (!allowed_change(s,field,value,g_mode)) return "Mode unavailable";
    if (old == value) return "Unchanged";
    if (!selectable(b,value) || !rec_context() || fx_get(b->get)() != old) return "Blocked by camera";
    fx_set(b->set)(value);
    struct rec_state after;
    if (rec_read(&after) && s->region == after.region && rec_bank(&after,field) == b &&
        rec_value(&after,field) == value && (field != 2 || after.fps == s->fps)) return "Applied";
    if (rec_context() && fx_region() == s->region && selectable(b,old) &&
        (field == 0 || fx_get(FX_FMT_GET)() == s->fmt) &&
        (field != 2 || fx_get(rate_banks[s->fmt-6]->get)() == s->fps) && fx_get(b->get)() == value)
        fx_set(b->set)(old);
    return rec_read(&after) && same_record(s,&after) ? "Failed, restored" : "Check Sony settings";
}

/* Menu UI only refreshes the selected row. On a dependent choice change,
 * invalidate the old selection and rebuild the choices before the next popup. */
static void record_select(PilotUiOption *, void *);
static const char *rec_names[3][8] = {{"Read current"},{"Read current"},{"Read current"}};
static unsigned rec_values[3][8];
static PilotUiOption rec_options[] = {
    {.label="File Format",.kind=PILOT_UI_OPT_ENUM,.choices=rec_names[0],.choice_count=1,.on_change=record_select},
    {.label="Rec Frame Rate",.kind=PILOT_UI_OPT_ENUM,.choices=rec_names[1],.choice_count=1,.on_change=record_select},
    {.label="Record Setting",.kind=PILOT_UI_OPT_ENUM,.choices=rec_names[2],.choice_count=1,.on_change=record_select},
    {.label="Read Camera Settings",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=record_select},
};
static struct rec_state shown;
static int rec_ready;
static void populate_record(const struct rec_state *s, int mode)
{
    rec_ready = s != NULL;
    if (s) shown = *s;
    for (int i=0; i<3; ++i) {
        PilotUiOption *o = rec_options+i;
        o->value = 0;
        o->choice_count = 1;
        rec_names[i][0] = "Read current";
        if (!s) continue;
        const struct bank *b = rec_bank(s,i);
        if (!b) { rec_names[i][0] = "Use Sony menu"; continue; }
        for (size_t k=0; k<REC_LEN(b->row) && b->row[k].va; ++k) {
            unsigned v = b->row[k].value;
            if (!allowed_change(s,i,v,mode)) continue;
            size_t n = o->choice_count++;
            rec_values[i][n] = v;
            rec_names[i][n] = i == 0 ? formats[v-6] : i == 1 ? rates[v] : qualities[v];
            if (v == rec_value(s,i)) o->value = (int)n;
        }
        if (o->choice_count == 1) rec_names[i][0] = "Locked";
    }
}
static void record_select(PilotUiOption *opt, void *user)
{
    (void)user;
    int field = (int)(opt - rec_options);
    struct rec_state current;
    const char *msg = "Reopen for values";
    pthread_mutex_lock(&g_state_lock);
    int ok = rec_read(&current);
    if (!ok) msg = "Check mode / proxy";
    else if (field < 3 && opt->value) {
        if (!rec_ready || !same_record(&current,&shown) || (size_t)opt->value >= opt->choice_count)
            msg = "Changed, read again";
        else msg = rec_change(&current,field,rec_values[field][opt->value]);
        ok = rec_read(&current);
    }
    populate_record(ok ? &current : NULL,g_mode);
    if (field == 3) opt->action_text = msg;
    pthread_mutex_unlock(&g_state_lock);
    toast(msg);
}
