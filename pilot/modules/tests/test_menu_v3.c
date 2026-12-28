/* Compile against the transformed, frozen menu SDK, not the upstream checkout. */
#include "pilot_menu_ui.c"
#include <assert.h>
int main(void) {
    const char *names[]={"pilot_menu_ui.so","pilot_checks.so","pilot_videomodel.so",
        "pilot_playback.so","pilot_looks.so","pilot_fwverify.so","pilot_raw.so",
        "pilot_burst.so","pilot_fan.so","pilot_cardspeed.so"};
    g_mods_loaded=1;
    g_mod_count=sizeof names/sizeof *names;
    for(size_t i=0;i<g_mod_count;i++) {
        strcpy(g_mod_names[i],names[i]);
        g_mod_enabled[i]=i!=7;
    }
    assert(pilot_ui_register_options_v1(names[0],g_menu_ui_options,1)==PILOT_STATUS_OK);
    const PilotUiPage *root=build_root_page(NULL);
    assert(root->component_count==6);
    int order[]={2,4,3,1,0};
    for(size_t i=0;i<5;i++) assert(root->components[i+1].label==g_mod_list_labels[order[i]]);
    const PilotUiPage *ext=resolve_page(root->components[5].target_page);
    assert(ext==&g_mod_opt_pages[0] && ext->component_count==4);
    for(size_t i=1;i<=3;i++) assert(ext->components[i].target_page==&g_modules_detail_pages[i+5]);
    assert(!strcmp(ext->components[2].value,ui_str()->toggle_off));
    g_menu_lang=PILOT_LANG_ZH; refresh_all_ui_language();
    ext=resolve_page(ext);
    assert(!strcmp(ext->title,"扩展功能"));
    assert(!strcmp(ext->components[2].value,ui_str()->toggle_off));
    g_active_page=ext;
    g_mod_enabled[7]=1;
    fx30_update_value(7,ui_str()->toggle_on);
    assert(!strcmp(ext->components[2].value,ui_str()->toggle_on));
    g_mod_enabled[2]=0;
    fx30_update_value(2,ui_str()->toggle_off);
    assert(!strcmp(root->components[1].value,ui_str()->toggle_off));
    assert(!strcmp(root->components[3].value,ui_str()->toggle_on));
    assert(build_root_page(NULL)->component_count==6);
    for(size_t i=0;i<g_mod_count;i++) assert(!strcmp(names[i],g_mod_names[i]));
    puts("OK: FX30 menu order, language, extension targets and manifest identity");
}
