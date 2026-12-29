#include <assert.h>
#include <stdio.h>
#include "../menu_layout/pilot_menu_layout.c"

static const char *json;
static PilotUiOption *actions;
static PilotStatus read_layout(const PilotFileApi *f,const char *name,void *dst,size_t cap,size_t *n) {
    assert(f && !strcmp(name,"layout.json"));
    if(!json) return PILOT_STATUS_IO;
    *n=strlen(json);
    if(*n>cap) *n=cap;
    memcpy(dst,json,*n);
    return PILOT_STATUS_OK;
}
PilotStatus pilot_ui_register_options_v1(const char *name,PilotUiOption *opts,size_t n) {
    assert(!strcmp(name,"pilot_menu_layout.so") && n==2);
    actions=opts;
    return PILOT_STATUS_OK;
}
int main(void) {
    PilotFileApi fs={.struct_size=sizeof fs,.read_bytes=read_layout};
    PilotApi api={.struct_size=sizeof api,.abi_version=PILOT_ABI_VERSION,.file=&fs};
    FxLayout out,defaults={0};
    assert(!pilot_module_init(&api) && actions);
    assert(!pilot_fx30_menu_layout_v1(&out,0));
    assert(pilot_fx30_menu_layout_v1(&out,sizeof out) && !memcmp(&out,&defaults,sizeof out));
    json="{\n \"version\":1,\"groups\":[\"monitoring\",\"photo\"],\"modules\":[\"fan\"],\"monitoring\":[\"grid\",\"checks\"],\"compact\":true}";
    actions[0].on_change(actions,NULL);
    assert(pilot_fx30_menu_layout_v1(&out,sizeof out) && out.compact && out.groups[2]==1 && out.groups[3]==2);
    assert(out.modules[fx_module_id("pilot_fan.so")]==1 && out.rows[2][fx_module_id("pilot_checks.so")]==2);
    json="{\"version\":2,\"settings_items\":[\"manage\",\"reload\"],\"grid_items\":[\"guides\"],\"style_items\":[\"dashed\"],\"video_items\":[\"reset\",\"mode\"]}";
    actions[0].on_change(actions,NULL);
    assert(pilot_fx30_menu_layout_v1(&out,sizeof out) && out.items[8][3]==1 && out.items[8][6]==2);
    assert(out.items[FX_GRID_MAIN][1]==1 && out.items[FX_GRID_STYLE][2]==1 && out.items[0][3]==1 && out.items[0][0]==2);
    assert(pilot_fx30_menu_layout_v1(&out,offsetof(FxLayout,items)));
    json="{\"version\":2,\"lcdcal_visible\":false,\"playback_items\":[\"lcdcal\",\"aspect\"]}";
    actions[0].on_change(actions,NULL);
    assert(pilot_fx30_menu_layout_v1(&out,sizeof out) && out.items[4][3]==FX_LAYOUT_HIDDEN && out.items[4][0]==2);
    json="{\"version\":2,\"playback_items\":[\"status\",\"lcdcal\"],\"lcdcal_visible\":true}";
    actions[0].on_change(actions,NULL);
    assert(pilot_fx30_menu_layout_v1(&out,sizeof out) && out.items[4][3]==2);
    FxLayout saved=out;
    const char *bad[]={"{\"version\":1,\"lcdcal_visible\":false}","{\"version\":2,\"lcdcal_visible\":1}",
        "{\"version\":2,\"lcdcal_visible\":true,\"lcdcal_visible\":false}","{}","{\"version\":3}","{\"version\":1,\"video_items\":[\"mode\"]}",
        "{\"version\":2,\"settings_items\":[\"reload\",\"reload\"]}","{\"version\":2,\"grid_items\":[\"shell\"]}",
        "{\"version\":2,\"style_items\":[\"typo\"]}","{\"version\":1,\"compact\":1}","{\"version\":1,\"version\":1}",
        "{\"version\":1,\"groups\":[\"video\",\"video\"]}","{\"version\":1,\"groups\":[\"bogus\"]}",
        "{\"version\":1,\"modules\":[\"desqueeze\"]}","{\"version\":1,\"modules\":[\"../fan\"]}",
        "{\"version\":1,\"monitoring\":[\"sdb\"]}","{\"version\":1,\"video\":[\"usbssd\",]}",
        "{\"version\":1,\"groups\":[", "{\"version\":1} extra", "{\"version\":1,}",NULL};
    for(size_t i=0;i<sizeof bad/sizeof *bad;i++) {
        json=bad[i]; actions[0].on_change(actions,NULL);
        assert(pilot_fx30_menu_layout_v1(&out,sizeof out) && !memcmp(&out,&saved,sizeof out));
    }
    char huge[4096]; memset(huge,' ',sizeof huge); memcpy(huge,"{\"version\":1}",13); huge[4095]=0;
    json=huge; actions[0].on_change(actions,NULL);
    assert(pilot_fx30_menu_layout_v1(&out,sizeof out) && !memcmp(&out,&saved,sizeof out));
    actions[1].on_change(actions+1,NULL);
    assert(pilot_fx30_menu_layout_v1(&out,sizeof out) && !memcmp(&out,&defaults,sizeof out));
    puts("OK: layout JSON schema, file limits, last-good and session reset");
}
