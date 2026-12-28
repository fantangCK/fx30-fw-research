/* Only the view is sorted. Module indices remain manifest indices. */
static int fx30_extension(const char *name)
{
    return !strcmp(name,"pilot_raw.so") || !strcmp(name,"pilot_burst.so") ||
           !strcmp(name,"pilot_fan.so");
}
static int fx30_rank(const char *name)
{
    if (!strcmp(name,"pilot_videomodel.so")) return 0;
    if (!strcmp(name,"pilot_looks.so")) return 1;
    if (!strcmp(name,"pilot_checks.so")) return 3;
    if (!strcmp(name,"pilot_menu_ui.so")) return 4;
    return 2;
}
static size_t fx30_sort_root(size_t count)
{
    size_t visible=1;
    int grouped=0;
    for(size_t i=0;i+1<count;i++)
        if (!strcmp(g_mod_names[i],"pilot_menu_ui.so") &&
            g_root_components[i+1].target_page==&g_mod_opt_pages[i]) grouped=1;
    PilotUiComponent rows[PILOT_LIST_ITEMS_MAX];
    for(int rank=0;rank<=4;rank++) {
        for(size_t i=0;i+1<count;i++) {
            const char *name=g_mod_names[i];
            if (fx30_rank(name)!=rank || !strcmp(name,"pilot_fwverify.so") ||
                !strcmp(name,"pilot_cardspeed.so")) continue;
            if (grouped && fx30_extension(name) &&
                g_root_components[i+1].target_page==&g_modules_detail_pages[i]) continue;
            rows[visible++]=g_root_components[i+1];
        }
    }
    for(size_t i=1;i<visible;i++) g_root_components[i]=rows[i];
    return visible;
}
static void fx30_update_value(size_t idx,const char *value)
{
    const PilotUiPage *pages[]={&g_pilot_root_page,g_active_page};
    for(size_t p=0;p<2;p++) {
        PilotUiPage const *page=pages[p];
        if (!page || (p && page==pages[0])) continue;
        PilotUiComponent *rows=g_root_components;
        if (p) {
            size_t owner=(size_t)(uintptr_t)page->user_data;
            if (owner>=g_mod_count || page!=&g_mod_opt_pages[owner]) continue;
            rows=g_mod_opt_comps[owner];
        }
        for(size_t r=0;r<page->component_count;r++) {
            if (rows[r].target_page!=&g_modules_detail_pages[idx] &&
                rows[r].target_page!=&g_mod_opt_pages[idx]) continue;
            rows[r].value=value;
            if (page==g_active_page) g_list_val_strings[r]=value;
        }
    }
}
