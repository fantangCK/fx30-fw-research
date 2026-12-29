/* Compile against the transformed, frozen menu SDK, not the upstream checkout. */
#include "pilot_menu_ui.c"
#include <assert.h>
static char card_pref[96],log_copy[96],log_source[]="Pilot startup\nTest line\n";
int Fsys_Seek(void *h,int64_t off,int whence,int64_t *size) {
    assert(h==log_source && !off);
    if(whence==SEEK_END) *size=strlen(log_source); else assert(whence==SEEK_SET);
    return 0;
}
static int io_fail,reading;
int Fsys_Open(const char *path,void **h,int flags) {
    if(io_fail==1) return -1;
    if(strstr(path,"/pilot/log.txt")) { assert(flags==1); *h=log_source; reading=1; return 0; }
    if(strstr(path,"/pilot/log-tail.txt")) { *h=log_copy; reading=flags==1; return 0; }
    if(!strstr(path,"/pilot/ui.pref")) return -1;
    *h=card_pref; reading=flags==1; return 0;
}
int Fsys_Read(void *h,void *out,size_t cap) {
    if(!reading) return 0;
    reading=0; size_t n=strlen(h); assert(n<=cap); memcpy(out,h,n);
    if(io_fail==2 && h!=log_source && n) ((char*)out)[0]='X';
    return (int)n;
}
int Fsys_Write(void *h,const void *data,size_t n) {
    assert(n<sizeof card_pref); memcpy(h,data,n); ((char*)h)[n]=0; return (int)n;
}
int Fsys_Close(void *h) { (void)h; return 0; }
int Fsys_Flush(void *h) { (void)h; return 0; }
static int test_pack;
int pilot_cl_current_v1(void) { return test_pack; }
static const char *rendered;
static void capture(void *sprite, const char *text) { (void)sprite; rendered=text; }
static void stock(void *sprite, uint32_t rid) { (void)sprite; (void)rid; rendered="stock"; }
static void test_native_cl(void) {
    g_orig_set_string_cstr=capture;
    g_orig_set_string_rid=stock;
    const char *st[]={"stock","stock","Provia","Leica Classic"};
    const char *in[]={"IN","FL2","Pro Neg. Hi","Leica Brass"};
    const char *sh[]={"stock","FL3","Eterna","Leica Teal"};
    for(test_pack=3;test_pack>=0;--test_pack) {
        pilot_set_string_rid_hook(NULL,0x021c770c);
        assert(!strcmp(rendered,st[test_pack]));
        pilot_lv_set_string_cstr_hook(NULL,"ST");
        assert(!strcmp(rendered,test_pack<2 ? "ST" : st[test_pack]));
        pilot_lv_set_string_cstr_hook(NULL,"IN");
        assert(!strcmp(rendered,in[test_pack]));
        pilot_set_string_rid_hook(NULL,0x021c6b10);
        assert(!strcmp(rendered,sh[test_pack]));
    }
    g_orig_set_string_cstr=NULL;
    g_orig_set_string_rid=NULL;
    puts("OK: FX30 native RID and text hooks, Leica/Fuji/FL2/FL3/stock");
}
static PilotUiOption *called;
static void change(PilotUiOption *o,void *user) { (void)user; called=o; }
/* The module owns the switch. An ACTION click count is not a recording state. */
static void record_change(PilotUiOption *o,void *user) {
    const char **reply=user;
    called=o;
    o->action_text=*reply;
}
static const char *layout_text;
static PilotStatus layout_read(const PilotFileApi *f,const char *path,void *dst,size_t cap,size_t *length) {
    assert(f && !strcmp(path,"layout.json") && strlen(layout_text)<cap);
    *length=strlen(layout_text); memcpy(dst,layout_text,*length);
    return PILOT_STATUS_OK;
}
int main(int argc,char **argv) {
    char temp[32];
    assert(!pilot_fx30_temp_text_v1("UPM 38.5 C"));
    g_lv_ui_available=1;
    assert(pilot_fx30_temp_text_v1("UPM 38.5 C"));
    assert(fx30_temp_snapshot(temp,sizeof temp) && !strcmp(temp,"UPM 38.5 C"));
    fx30_temp_until=1;
    assert(!fx30_temp_snapshot(temp,sizeof temp));
    assert(pilot_fx30_temp_text_v1(NULL) && !fx30_temp_snapshot(temp,sizeof temp));
    g_lv_ui_available=0;
    test_native_cl();
    const char *names[]={"pilot_menu_ui.so","pilot_checks.so","pilot_videomodel.so",
        "pilot_playback.so","pilot_looks.so","pilot_menu_layout.so","pilot_raw.so",
        "pilot_burst.so","pilot_fan.so","pilot_cardspeed.so","pilot_monitor.so","pilot_precapture.so","pilot_canvas.so"};
    g_mods_loaded=1;
    g_mod_count=sizeof names/sizeof *names;
    for(size_t i=0;i<g_mod_count;i++) {
        strcpy(g_mod_names[i],names[i]);
        g_mod_enabled[i]=i!=7;
    }
    assert(pilot_ui_register_options_v1(names[0],g_menu_ui_options,1)==PILOT_STATUS_OK);
    PilotUiOption checks[]={
        {.label="Sampled Peak",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="ADC14 Selector Status",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="Sensor Status",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="RAW Menu Slot",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="CP UIPC Bridge",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="CP UIPC Probe",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="ADC14 Echo Write Test",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="LCD Calibration Table",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="SDB Diagnostics",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="Temperature (Highest Zone)",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="Next Thermal Zone",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="Sensor Temperature",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="Battery Temperature",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="Temperature Display",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="UPM Box Temperature",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=change}};
    const char *choices[]={"Standard","4K Open Gate"};
    PilotUiOption video[]={
        {.label="Video Mode",.kind=PILOT_UI_OPT_ENUM,.choices=choices,.choice_count=2,.on_change=change},
        {.label="Video Pipeline",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="Encoder Status",.kind=PILOT_UI_OPT_ACTION,.on_change=change}};
    PilotUiOption fan={.label="Still Fan",.kind=PILOT_UI_OPT_BOOL,.on_change=change};
    const char *durations[]={"1s","2s","3s","5s"};
    const char *meter_modes[]={"Off","Luma","RGB Parade","RGB Wave","RGB Hist"};
    const char *meter_curves[]={"Rec.709","S-Log3"};
    PilotUiOption monitor[]={
        {.label="OPD Scope",.kind=PILOT_UI_OPT_ENUM,.choices=meter_modes,.choice_count=5,.on_change=change},
        {.label="OPD Curve",.kind=PILOT_UI_OPT_ENUM,.choices=meter_curves,.choice_count=2,.on_change=change},
        {.label="OPD Source",.kind=PILOT_UI_OPT_ACTION,.on_change=change}};
    PilotUiOption precapture[]={
        {.label="Pre-Capture",.kind=PILOT_UI_OPT_BOOL,.on_change=change},
        {.label="Pre-Capture Duration",.kind=PILOT_UI_OPT_ENUM,.choices=durations,.choice_count=4,.on_change=change},
        {.label="Pre-Capture Status",.kind=PILOT_UI_OPT_ACTION,.on_change=change}};
    assert(!pilot_ui_register_options_v1(names[1],checks,sizeof checks/sizeof *checks));
    assert(!pilot_ui_register_options_v1(names[2],video,sizeof video/sizeof *video));
    assert(!pilot_ui_register_options_v1(names[8],&fan,1));
    assert(!pilot_ui_register_options_v1(names[10],monitor,sizeof monitor/sizeof *monitor));
    assert(!pilot_ui_register_options_v1(names[11],precapture,sizeof precapture/sizeof *precapture));
    const PilotUiPage *root=build_root_page(NULL);
    /* Absent layout registration: version first, then the untouched catalog. */
    assert(root->component_count==1+g_mod_count && root->components[0].target_page==&g_pilot_version_page);
    for(size_t i=0;i<g_mod_count;i++) {
        assert(root->components[i+1].label==g_mod_list_labels[i]);
        assert(root->components[i+1].target_page==(find_module_opt_reg(names[i])?&g_mod_opt_pages[i]:&g_modules_detail_pages[i]));
    }
    assert(argc==3);
    char example[2049];
    FILE *fp=fopen(argv[2],"rb"); assert(fp);
    size_t bytes=fread(example,1,sizeof example,fp); fclose(fp);
    assert(bytes && bytes<sizeof example); example[bytes]=0; layout_text=example;
    void *layout=dlopen(argv[1],RTLD_NOW|RTLD_GLOBAL); assert(layout);
    PilotStatus (*start)(const PilotApi *)=dlsym(layout,"pilot_module_init");
    PilotFileApi file={.struct_size=sizeof file,.read_bytes=layout_read};
    PilotApi api={.struct_size=sizeof api,.abi_version=PILOT_ABI_VERSION,.file=&file};
    layout_text="{bad";
    assert(start && !start(&api));
    PilotModOptReg *layout_reg=find_module_opt_reg("pilot_menu_layout.so");
    assert(layout_reg && build_root_page(NULL)->components[0].target_page==&g_pilot_version_page);
    layout_text="{\"version\":1,\"groups\":[\"video\"]}";
    layout_reg->options[0].on_change(layout_reg->options,NULL);
    g_mod_enabled[5]=0;
    assert(build_root_page(NULL)->components[0].target_page==&g_pilot_version_page);
    g_mod_enabled[5]=1;
    assert(build_root_page(NULL)->component_count==9);
    size_t counts[]={4,3,4,3,3,5,5,14,8};
    for(size_t i=0;i<9;i++) {
        const PilotUiPage *page=resolve_page(root->components[i].target_page);
        assert(page==&fx_pages[i] && page->component_count==counts[i]);
        assert(!strcmp(page->title,root->components[i].label));
    }
    const PilotUiPage *diag=resolve_page(&fx_pages[7]);
    for(size_t i=0;i<14;i++) assert(diag->components[i].kind==PILOT_UI_COMP_TOGGLE);
    g_active_page=resolve_page(&fx_pages[2]);
    assert(pilot_handle_opt_list_click(NULL,2) && called==&monitor[2]);
    g_pilot_2a7_mod_idx=10; g_pilot_2a7_row_idx=0; pilot_2a7_apply_selection(3);
    assert(called==&monitor[0] && monitor[0].value==3);
    g_pilot_2a7_row_idx=1; pilot_2a7_apply_selection(1);
    assert(called==&monitor[1] && monitor[1].value==1);
    g_active_page=resolve_page(&fx_pages[3]);
    assert(g_active_page->component_count==3 && checks[1].value==0);
    assert(pilot_handle_opt_list_click(NULL,0) && called==&precapture[0]);
    assert(pilot_handle_opt_list_click(NULL,2) && called==&precapture[2]);
    g_active_page=resolve_page(&fx_pages[7]);
    assert(pilot_handle_opt_list_click(NULL,3) && called==&checks[1] && checks[1].value==1);
    g_active_page=resolve_page(&fx_pages[5]);
    assert(g_active_page->components[2].kind==PILOT_UI_COMP_TOGGLE);
    assert(pilot_handle_opt_list_click(NULL,2) && called==&checks[14]);
    assert(pilot_handle_opt_list_click(NULL,4) && called==checks);
    g_pilot_2a7_mod_idx=8; g_pilot_2a7_row_idx=0; pilot_2a7_apply_selection(0);
    assert(called==&fan && fan.value==1);
    g_active_page=resolve_page(&fx_pages[0]);
    pilot_2a7_apply_selection(1); assert(!video[0].value);
    g_pilot_2a7_mod_idx=2; pilot_2a7_apply_selection(1); assert(video[0].value==1);
    assert(pilot_handle_opt_list_click(NULL,3) && !video[0].value && called==&video[0]);
    assert(resolve_page(fx_rows[FX_SETTINGS][3].target_page)->component_count==g_mod_count);
    const size_t expected[]={2,4,3,8,1,6,7,9,12,10,11,0,5};
    for(size_t i=0;i<g_mod_count;i++) {
        size_t owner=expected[i];
        assert(fx_manage_row[owner]==i);
        assert(fx_rows[FX_MANAGE][i].target_page==(find_module_opt_reg(g_mod_names[owner])?&g_mod_opt_pages[owner]:&g_modules_detail_pages[owner]));
    }
    assert(fx_rows[FX_MANAGE][fx_manage_row[6]].target_page==&g_modules_detail_pages[6]);
    assert(fx_rows[FX_MANAGE][fx_manage_row[7]].target_page==&g_modules_detail_pages[7]);
    assert(!strchr(fx_rows[5][4].value,'('));
    assert(fx_rows[FX_SETTINGS][5].target_page==&g_pilot_version_page);
    g_active_page=resolve_page(&fx_pages[7]);
    assert(pilot_handle_opt_list_click(NULL,13) && !strcmp(log_copy,log_source));
    assert(!strcmp(fx_export.action_text,"log-tail.txt"));
    io_fail=2; fx_export_log(&fx_export,NULL); assert(!strcmp(fx_export.action_text,"Export failed")); io_fail=0;
    g_active_page=resolve_page(&fx_pages[FX_SETTINGS]);
    g_pilot_2a7_mod_idx=0; g_pilot_2a7_row_idx=1; pilot_2a7_apply_selection(1);
    assert(!fx_boot && fx_osd);
    g_lv_ui_available=1; assert(!pilot_ui_text_show_v1("test",1000));
    g_menu_lang=PILOT_LANG_ZH;
    const char *osd_messages[]={"No OPD source","Waiting for OPD","No still source / writer",
                                "OFF: No SSD daemon","ON: Slot 1","Ejecting"};
    for(size_t i=0;i<sizeof osd_messages/sizeof *osd_messages;i++) {
        assert(!pilot_ui_text_show_v1(osd_messages[i],1000));
        assert(!strcmp(g_lv_banner_text,osd_messages[i]));
    }
    assert(!pilot_ui_text_show_v1("\xe4\xb8\xad",1000));
    assert(!strcmp(g_lv_banner_text,"Check Pilot menu"));
    assert(g_menu_lang==PILOT_LANG_ZH);
    g_menu_lang=PILOT_LANG_EN;
    g_pilot_2a7_row_idx=2; pilot_2a7_apply_selection(1);
    assert(!fx_osd && !g_lv_banner_active && pilot_ui_text_show_v1("test",1000)==PILOT_STATUS_DISABLED);
    g_pilot_2a7_row_idx=0; pilot_2a7_apply_selection(PILOT_LANG_ZH);
    fx_boot=fx_osd=1; g_menu_lang=PILOT_LANG_EN; fx_load_settings();
    assert(g_menu_lang==PILOT_LANG_ZH && !fx_boot && !fx_osd);
    assert(!fx_parse_settings("UI1 lang=en boot=1 osd=1\nextra"));
    g_pilot_2a7_row_idx=4; pilot_2a7_apply_selection(0); assert(!fx_osd);
    for(io_fail=1;io_fail<=2;io_fail++) { pilot_2a7_apply_selection(1); assert(!fx_boot && !fx_osd && !fx_prefs[2].value); }
    io_fail=0; pilot_2a7_apply_selection(1);
    assert(fx_boot && fx_osd && g_menu_lang==PILOT_LANG_EN && !g_mod_enabled[7]);
    g_active_page=resolve_page(&fx_pages[FX_MANAGE]);
    g_menu_lang=PILOT_LANG_ZH; refresh_all_ui_language();
    assert(!strcmp(resolve_page(&fx_pages[FX_SETTINGS])->title,"09  Pilot 设置"));
    assert(!strcmp(root->components[0].label,"01  视频设置"));
    size_t cardspeed_row=fx_manage_row[9];
    assert(!strcmp(fx_rows[FX_MANAGE][cardspeed_row].label,"卡速保护"));
    size_t burst_row=fx_manage_row[7];
    assert(!strcmp(fx_rows[FX_MANAGE][burst_row].value,ui_str()->toggle_off));
    g_mod_enabled[7]=1; fx30_update_value(7,ui_str()->toggle_on);
    assert(!strcmp(fx_rows[FX_MANAGE][burst_row].value,ui_str()->toggle_on));
    assert(build_root_page(NULL)->component_count==9);
    assert(fx_manage_row[10] < g_mod_count && fx_manage_row[11] < g_mod_count);
    for(size_t i=0;i<g_mod_count;i++) assert(!strcmp(names[i],g_mod_names[i]));
    /* Legacy registry may have applied the startup locale before registration. */
    assert(resolve_page(&fx_pages[6])->components[0].kind==PILOT_UI_COMP_TEXT);
    strcpy(g_mod_names[g_mod_count],"pilot_sdb.so");
    g_mod_enabled[g_mod_count++]=1;
    PilotUiOption localized[]={
        {.label="远程 Shell",.kind=PILOT_UI_OPT_BOOL},
        {.label="调试模块执行",.kind=PILOT_UI_OPT_BOOL},
        {.label="远程重启",.kind=PILOT_UI_OPT_BOOL},
        {.label="WiFi 配置",.kind=PILOT_UI_OPT_ENUM},
        {.label="重启相机",.kind=PILOT_UI_OPT_ACTION}};
    assert(!pilot_ui_register_options_v1("pilot_sdb.so",localized,5));
    for(int zh=1;zh>=0;zh--) {
        g_menu_lang=zh?PILOT_LANG_ZH:PILOT_LANG_EN;
        const PilotUiPage *wifi=resolve_page(&fx_pages[6]);
        for(size_t j=0;j<5;j++) {
            assert(wifi->components[j].kind==PILOT_UI_COMP_TOGGLE);
            assert(fx_find(&fx_groups[6].rows[j],g_mod_count-1)==&localized[j]);
        }
    }
    localized[0].label="Unknown";
    assert(resolve_page(&fx_pages[6])->components[0].kind==PILOT_UI_COMP_TEXT);
    assert(resolve_page(&fx_pages[0])->component_count==4);
    assert(resolve_page(&fx_pages[3])->component_count==3);
    assert(resolve_page(&fx_pages[7])->component_count==14);
    assert(!strcmp(fx30_menu_text("pilot_usbssd.so","Mounted RW",1),"已读写挂载"));
    strcpy(g_mod_names[g_mod_count],"pilot_usbssd.so");
    g_mod_enabled[g_mod_count++]=1;
    const char *ssd_reply="OFF: No SSD daemon";
    static const char *const ssd_keys[]={
        "USB SSD Record","USB SSD Status","USB SSD Disk","USB SSD Transport",
        "USB SSD VBUS","USB SSD Bus","USB SSD Preflight","USB Host Status",
        "USB Disk Status","USB SSD Photo","USB SSD Slot","USB SSD Eject"};
    PilotUiOption ssd[12];
    for(size_t i=0;i<12;i++) ssd[i]=(PilotUiOption){.label=ssd_keys[i],.kind=PILOT_UI_OPT_ACTION,.on_change=change};
    ssd[0].action_text="OFF"; ssd[0].on_change=record_change; ssd[0].user=&ssd_reply;
    ssd[10].action_text="Slot 1";
    size_t usb=fx_owner("pilot_usbssd.so");
    /* Missing keys must not redirect a shortcut to another option. */
    assert(!pilot_ui_register_options_v1("pilot_usbssd.so",ssd,10));
    assert(resolve_page(&fx_pages[0])->component_count==5);
    assert(!pilot_ui_register_options_v1("pilot_usbssd.so",ssd,12));
    build_root_page(NULL);
    g_active_page=resolve_page(&fx_pages[0]);
    assert(g_active_page->component_count==7);
    assert(!strcmp(fx_rows[0][4].label,"USB SSD Record") && !strcmp(fx_rows[0][4].value,"OFF"));
    assert(pilot_handle_opt_list_click(NULL,4) && called==ssd);
    assert(!strcmp(g_list_val_strings[4],"OFF: No SSD daemon"));
    assert(!strcmp(resolve_page(&fx_pages[0])->components[4].value,"OFF: No SSD daemon"));
    ssd_reply="ON: Slot 1";
    assert(pilot_handle_opt_list_click(NULL,4) && !strcmp(g_list_val_strings[4],"ON: Slot 1"));
    ssd_reply="OFF";
    assert(pilot_handle_opt_list_click(NULL,4) && !strcmp(g_list_val_strings[4],"OFF"));
    for(size_t i=0;i<2;i++) {
        assert(!strcmp(fx_rows[0][5+i].label,ssd_keys[10+i]));
        assert(pilot_handle_opt_list_click(NULL,5+i) && called==&ssd[10+i]);
    }
    g_active_page=resolve_page(&fx_pages[3]);
    assert(g_active_page->component_count==4 && !strcmp(fx_rows[3][3].label,"Save Photos to SSD"));
    assert(pilot_handle_opt_list_click(NULL,3) && called==&ssd[9]);
    g_active_page=resolve_page(&fx_pages[7]);
    assert(g_active_page->component_count==16);
    for(size_t i=0;i<2;i++) assert(pilot_handle_opt_list_click(NULL,14+i) && called==&ssd[7+i]);
    resolve_page(&fx_pages[FX_MANAGE]);
    const PilotUiPage *details=fx_rows[FX_MANAGE][fx_manage_row[usb]].target_page;
    assert(details==&g_mod_opt_pages[usb]);
    g_active_page=resolve_page(details);
    assert(g_active_page->component_count==13);
    assert(g_active_page->components[12].target_page==&g_modules_detail_pages[usb]);
    for(size_t i=0;i<12;i++) assert(pilot_handle_opt_list_click(NULL,i) && called==&ssd[i]);
    fx_return_from_options(usb);
    assert(g_return_list_page==&fx_pages[FX_MANAGE] && g_return_list_item==PILOT_ITEM_ID_BASE+fx_manage_row[usb]);
    assert(!strcmp(fx30_menu_text("pilot_monitor.so","No OPD source",1),"无 OPD 数据源"));
    assert(!strcmp(fx30_menu_text("pilot_precapture.so","No still source / writer",1),"未接入照片源或写入端"));
    /* Add the last owner without displacing the registered USB module. */
    assert(g_mod_count==15);
    size_t grid=g_mod_count++;
    g_mod_enabled[grid]=1;
    strcpy(g_mod_names[grid],"pilot_grid.so");
    assert(resolve_page(&fx_pages[2])->component_count==4);
    PilotUiOption composition={.label="Composition",.kind=PILOT_UI_OPT_BOOL,.on_change=change};
    assert(!pilot_ui_register_options_v1("pilot_grid.so",&composition,1));
    assert(resolve_page(&fx_pages[2])->component_count==5);
    assert(fx_rows[2][4].target_page==&g_mod_opt_pages[grid] && !fx_rows[2][4].value);
    assert(!strcmp(fx30_menu_text("pilot_grid.so","No image viewport",1),"未确认图像视口"));
    FxMenuRow snap;
    assert(pilot_fx30_menu_snapshot_v1(grid,-1,&snap) && snap.registered && snap.options==1);
    assert(pilot_fx30_menu_snapshot_v1(grid,0,&snap) && *snap.label);
    assert(!pilot_fx30_menu_snapshot_v1(grid,1,&snap));
    assert(pilot_fx30_menu_snapshot_v1(fx_owner("pilot_sdb.so"),-1,&snap) && !snap.options);
    PilotUiOption grid_state={.label="Grid Status",.kind=PILOT_UI_OPT_ACTION,.action_text="Off",.on_change=change};
    assert(!pilot_ui_register_options_v1("pilot_grid.so",&grid_state,1));
    g_active_page=resolve_page(&fx_pages[2]);
    fx30_update_value(grid,ui_str()->toggle_on);
    assert(!strcmp(fx_rows[2][4].value,"Off"));
    grid_state.action_text="LCD 16:9";
    layout_text=example;
    layout_reg->options[0].on_change(layout_reg->options,NULL);
    assert(!strcmp(layout_reg->options[0].action_text,"JSON loaded"));
    assert(build_root_page(NULL)->components[0].target_page==&fx_pages[2]);
    layout_text="{\"version\":1,\"groups\":[\"monitoring\",\"photo\"],\"modules\":[\"monitor\",\"grid\",\"looks\"],"
                "\"monitoring\":[\"grid\",\"monitor\"],\"compact\":true}";
    layout_reg->options[0].on_change(layout_reg->options,NULL);
    char manifest[sizeof g_mod_names]; memcpy(manifest,g_mod_names,sizeof manifest);
    root=build_root_page(NULL);
    assert(root->component_count<9 && root->components[0].target_page==&fx_pages[2]);
    assert(!strcmp(root->components[0].label,"01  Monitoring"));
    assert(!strcmp(root->components[1].label,"02  Photography"));
    g_menu_lang=PILOT_LANG_ZH; refresh_all_ui_language();
    assert(!strcmp(root->components[0].label,"01  监看工具"));
    g_active_page=resolve_page(root->components[0].target_page);
    assert(g_active_page->components[0].target_page==&g_mod_opt_pages[grid]);
    assert(!strcmp(g_active_page->components[0].value,"屏幕 16:9"));
    assert(pilot_handle_opt_list_click(NULL,3) && called==&monitor[2]);
    g_pilot_2a7_mod_idx=10; g_pilot_2a7_row_idx=1; pilot_2a7_apply_selection(4);
    assert(called==&monitor[0] && monitor[0].value==4);
    g_saved_root_item=PILOT_ITEM_ID_BASE; fx_return_from_options(grid);
    assert(g_return_list_page==&fx_pages[2] && g_return_list_item==PILOT_ITEM_ID_BASE);
    resolve_page(&fx_pages[FX_MANAGE]);
    assert(fx_manage_row[10]==0 && fx_manage_row[grid]==1 && fx_manage_row[4]==2);
    assert(!memcmp(manifest,g_mod_names,sizeof manifest));
    g_active_page=resolve_page(&fx_pages[FX_SETTINGS]);
    assert(g_active_page->component_count==8 && !strcmp(fx_rows[FX_SETTINGS][6].value,"布局已加载"));
    layout_text="{\"version\":1,\"groups\":[\"settings\"],\"video\":[\"usbssd\"],\"photo\":[\"checks\",\"usbssd\"],\"compact\":true}";
    assert(pilot_handle_opt_list_click(NULL,6));
    assert(root->components[0].target_page==&fx_pages[2]); /* no mid-page reflow */
    g_saved_root_item=PILOT_ITEM_ID_BASE+(uint32_t)root->component_count-1;
    g_return_list_pending=1; g_return_list_page=root;
    root=build_root_page(NULL);
    assert(root->components[0].target_page==&fx_pages[FX_SETTINGS] && g_return_list_item==PILOT_ITEM_ID_BASE);
    g_active_page=resolve_page(&fx_pages[0]);
    assert(g_active_page->component_count==5); /* SSD controls, video mode and reset */
    assert(!strcmp(fx_rows[0][0].label,"SSD 外录开关"));
    assert(!strcmp(fx_rows[0][1].label,"SSD 槽位"));
    assert(!strcmp(fx_rows[0][2].label,"弹出 SSD"));
    ssd_reply="OFF: No SSD daemon";
    assert(pilot_handle_opt_list_click(NULL,0) && called==ssd);
    assert(!strcmp(g_list_val_strings[0],"OFF: 无 SSD 服务"));
    assert(!strcmp(ssd[0].action_text,"OFF: No SSD daemon"));
    assert(pilot_handle_opt_list_click(NULL,1) && called==&ssd[10]);
    assert(pilot_handle_opt_list_click(NULL,2) && called==&ssd[11]);
    assert(fx_visible_row(0,0)==&fx_groups[0].rows[4]);
    video[0].value=1;
    assert(pilot_handle_opt_list_click(NULL,4) && called==video && video[0].value==0);
    g_active_page=resolve_page(&fx_pages[3]);
    assert(g_active_page->component_count==4 && !strcmp(fx_rows[3][0].label,"照片外存"));
    assert(pilot_handle_opt_list_click(NULL,0) && !strcmp(called->label,"USB SSD Photo"));
    assert(pilot_handle_opt_list_click(NULL,1) && called==precapture);
    g_active_page=resolve_page(&fx_pages[FX_SETTINGS]); layout_text="{bad";
    assert(pilot_handle_opt_list_click(NULL,6) && !strcmp(fx_rows[FX_SETTINGS][6].value,"布局无效"));
    assert(build_root_page(NULL)->components[0].target_page==&fx_pages[FX_SETTINGS]);
    g_active_page=resolve_page(&fx_pages[FX_SETTINGS]);
    assert(pilot_handle_opt_list_click(NULL,7));
    assert(build_root_page(NULL)->components[0].target_page==&g_pilot_version_page);
    assert(g_return_list_item==PILOT_ITEM_ID_BASE);
    assert(!memcmp(manifest,g_mod_names,sizeof manifest));
    /* Full card: the last two modules must be reachable on page two. */
    const char *full="{\"modules\":[\"pilot_menu_ui.so\",\"pilot_sdb.so\",\"pilot_checks.so\","
        "\"pilot_videomodel.so\",\"pilot_playback.so\",\"pilot_looks.so\",\"pilot_raw.so\","
        "\"pilot_burst.so\",\"pilot_fan.so\",\"pilot_cardspeed.so\",\"pilot_canvas.so\","
        "\"pilot_monitor.so\",\"pilot_precapture.so\",\"pilot_usbssd.so\",\"pilot_grid.so\",\"pilot_menu_layout.so\"]}";
    parse_modules_json(full);
    assert(g_mod_count==16 && fx_owner("pilot_menu_layout.so")==15);
    g_return_list_pending=0;
    /* Keep Layout in the 15-entry catalog; drop an unregistered module. */
    strcpy(g_mod_names[7],g_mod_names[15]);
    g_mod_count=15;
    root=build_root_page(NULL);
    assert(g_mod_count==15 && root->component_count==16 && !fx_turn_root(15));
    assert(root->components[15].label==g_mod_list_labels[14]);
    parse_modules_json(full);
    root=build_root_page(NULL);
    assert(root->component_count==16 && root->components[0].target_page==&g_pilot_version_page);
    assert(root->components[14].label==g_mod_list_labels[13] && !root->components[15].target_page);
    assert(strstr(root->title,"(1/2)") && !fx_turn_root(14) && fx_turn_root(15));
    g_active_page=root=build_root_page(NULL);
    assert(root->component_count==3 && !root->components[0].target_page && strstr(root->title,"(2/2)"));
    assert(root->components[1].label==g_mod_list_labels[14] && root->components[2].target_page==&g_mod_opt_pages[15]);
    g_saved_root_item=PILOT_ITEM_ID_BASE+2;
    g_return_list_page=root; g_return_list_item=g_saved_root_item;
    fx_return_from_options(15);
    assert(g_return_list_page==root && g_return_list_item==PILOT_ITEM_ID_BASE+2);
    assert(build_root_page(NULL)->components[2].target_page==&g_mod_opt_pages[15]);
    g_menu_lang=PILOT_LANG_ZH; refresh_all_ui_language();
    assert(!strcmp(root->components[0].label,"上一页"));
    g_menu_lang=PILOT_LANG_EN; refresh_all_ui_language();
    assert(!strcmp(root->components[0].label,"Previous Page") && !strcmp(root->components[2].label,"Menu Layout"));
    fx30_update_value(15,ui_str()->toggle_off);
    assert(!strcmp(root->components[2].value,ui_str()->toggle_off));
    assert(!fx_turn_root(2) && fx_turn_root(0));
    assert(build_root_page(NULL)->components[0].target_page==&g_pilot_version_page);
    puts("OK: upstream root, 15/16-module pagination, labels, toggle and return focus");
    layout_text="{\"version\":2}";
    layout_reg->options[0].on_change(layout_reg->options,NULL);
    assert(build_root_page(NULL)->components[0].target_page==&g_pilot_version_page);
    layout_text="{\"version\":1,\"groups\":[\"video\"]}";
    layout_reg->options[0].on_change(layout_reg->options,NULL);
    build_root_page(NULL);
    g_active_page=resolve_page(&fx_pages[FX_MANAGE]);
    assert(g_active_page->component_count==16 && fx_manage_row[15]==15);
    assert(fx_rows[FX_MANAGE][15].target_page==&g_mod_opt_pages[15]);
    assert(g_modules_detail_pages[15].component_count==3 && g_mod_opt_pages[15].build_dynamic);
    assert(pilot_fx30_menu_snapshot_v1(15,-1,&snap) && snap.registered && snap.options==2);
    assert(!pilot_fx30_menu_snapshot_v1(16,-1,&snap));
    g_menu_lang=PILOT_LANG_EN; refresh_all_ui_language();
    assert(!strcmp(fx_rows[FX_MANAGE][15].label,"Menu Layout"));
    g_active_page=resolve_page(&fx_pages[FX_SETTINGS]);
    layout_text="{\"version\":1,\"modules\":[\"menu_layout\",\"grid\"]}";
    assert(pilot_handle_opt_list_click(NULL,6));
    build_root_page(NULL); resolve_page(&fx_pages[FX_MANAGE]);
    assert(fx_manage_row[15]==0 && fx_manage_row[14]==1 && !strcmp(g_mod_names[1],"pilot_sdb.so"));
    assert(fx_rows[FX_MANAGE][0].target_page==&g_mod_opt_pages[15]);
    assert(resolve_page(&fx_pages[FX_SETTINGS])->components[5].target_page==&g_pilot_version_page);
    /* Layout v2: use the same source identity for display, confirm and picker. */
    layout_text="{\"version\":2,\"settings_items\":[\"manage\",\"about\",\"reload\"],"
        "\"video_items\":[\"reset\",\"mode\"],\"grid_items\":[\"guides\",\"area\"],\"style_items\":[\"dashed\"]}";
    layout_reg->options[0].on_change(layout_reg->options,NULL);
    root=build_root_page(NULL);
    g_active_page=resolve_page(&fx_pages[FX_SETTINGS]);
    assert(fx_rows[FX_SETTINGS][0].target_page==&fx_pages[FX_MANAGE]);
    assert(fx_rows[FX_SETTINGS][1].target_page==&g_pilot_version_page && fx_settings_manage_row()==0);
    assert(fx_visible_row(FX_SETTINGS,2)==&fx_groups[FX_SETTINGS].rows[6]);
    g_active_page=resolve_page(&fx_pages[0]); video[0].value=1;
    assert(pilot_handle_opt_list_click(NULL,0) && !video[0].value && called==video);
    PilotUiOption grid_rows[6]={{.label="Reference Area",.kind=PILOT_UI_OPT_ENUM,.choices=choices,.choice_count=2,.on_change=change},
        {.label="Guides",.kind=PILOT_UI_OPT_ENUM,.choices=choices,.choice_count=2,.on_change=change},
        {.label="Framing"},{.label="Line Style"},{.label="Presets and Tuning"},{.label="Grid Status"}};
    assert(!pilot_ui_register_options_v1("pilot_grid.so",grid_rows,6));
    g_active_page=resolve_page(&g_mod_opt_pages[14]);
    assert(!strcmp(g_active_page->components[0].label,"Guides"));
    g_pilot_2a7_mod_idx=14; g_pilot_2a7_row_idx=0; pilot_2a7_apply_selection(1);
    assert(called==grid_rows+1 && grid_rows[1].value && !grid_rows[0].value);
    assert(pilot_handle_opt_list_click(NULL,1) && called==grid_rows);
    PilotUiOption style[]={{.label="Line Color"},{.label="Opacity"},{.label="Dashed"}};
    assert(fx_option_source(14,style,3,0)==2 && fx_option_source(3,style,3,0)==0);
    /* Stand in for a different 16-module build without adding a 17th slot. */
    strcpy(g_mod_names[9],"pilot_lcdcal.so");
    layout_text="{\"version\":2,\"playback_items\":[\"lcdcal\"]}";
    layout_reg->options[0].on_change(layout_reg->options,NULL);
    build_root_page(NULL);
    assert(resolve_page(&fx_pages[4])->component_count==3);
    PilotUiOption lcd={.label="Preview Status",.kind=PILOT_UI_OPT_ACTION,.action_text="Chart only"};
    PilotUiOption embedded[6]={{.label="Profile"},{.label="Reference Chart"},[5]=lcd};
    assert(!pilot_ui_register_options_v1("pilot_canvas.so",embedded,6));
    build_root_page(NULL);
    assert(resolve_page(&fx_pages[4])->component_count==4);
    assert(fx_rows[4][0].target_page==&g_mod_opt_pages[10] && !strcmp(fx_rows[4][0].value,"Chart only"));
    g_saved_root_item=PILOT_ITEM_ID_BASE+4; fx_return_from_options(10);
    assert(g_return_list_page==&fx_pages[4] && g_return_list_item==PILOT_ITEM_ID_BASE);
    layout_text="{\"version\":2,\"lcdcal_visible\":false,\"playback_items\":[\"lcdcal\",\"aspect\"]}";
    layout_reg->options[0].on_change(layout_reg->options,NULL);
    build_root_page(NULL);
    assert(resolve_page(&fx_pages[4])->component_count==3);
    layout_text="{\"version\":2,\"playback_items\":[\"lcdcal\"],\"lcdcal_visible\":true}";
    layout_reg->options[0].on_change(layout_reg->options,NULL);
    assert(!pilot_ui_register_options_v1("pilot_lcdcal.so",&lcd,1));
    build_root_page(NULL);
    assert(resolve_page(&fx_pages[4])->component_count==4);
    assert(fx_rows[4][0].target_page==&g_mod_opt_pages[9] && !strcmp(fx_rows[4][0].value,"Chart only"));
    g_saved_root_item=PILOT_ITEM_ID_BASE+4; fx_return_from_options(9);
    assert(g_return_list_page==&fx_pages[4] && g_return_list_item==PILOT_ITEM_ID_BASE);
    /* New UI: the sixth legacy status row opens More. Picker failure must not
     * silently increment a value. Real picker commits address the selected row. */
    static const char *const steps[]={"-7","-6","-5","-4","-3","-2","-1","0","+1","+2","+3","+4","+5","+6","+7"};
    PilotUiOption params[8]={{.label="Temperature",.kind=PILOT_UI_OPT_ENUM,.choices=steps,.choice_count=15,.value=7,.on_change=change},
        [7]={.label="Blue",.kind=PILOT_UI_OPT_ENUM,.choices=steps,.choice_count=15,.value=7,.on_change=change}};
    embedded[2]=(PilotUiOption){.label="Adjust Colors",.kind=PILOT_UI_OPT_SUBMENU,.sub_options=params,.sub_count=8};
    embedded[5].kind=PILOT_UI_OPT_SUBMENU;
    assert(fx_canvas_has_lcdcal(find_module_opt_reg("pilot_canvas.so")));
    g_active_page=resolve_page(&g_mod_opt_pages[10]);
    assert(!strcmp(g_active_page->components[5].label,"More Options"));
    g_opt_sub_mod_idx=10; g_opt_sub_depth=1; g_opt_sub_opts[0]=params; g_opt_sub_counts[0]=8;
    g_active_page=resolve_page(&g_mod_opt_pages[10]); called=NULL;
    assert(pilot_handle_opt_list_click(NULL,0) && !called && params[0].value==7);
    g_pilot_2a7_mod_idx=10; g_pilot_2a7_row_idx=7; pilot_2a7_apply_selection(14);
    assert(called==params+7 && params[7].value==14 && params[0].value==7);
    g_opt_sub_depth=0;
    PilotUiOption readonly={.label="Full LCD",.kind=PILOT_UI_OPT_ACTION,.action_text="Not supported"};
    PilotUiOption seven[]={
        {.label="Profile"},
        {.label="Live View Calibration",.kind=PILOT_UI_OPT_SUBMENU,.action_text="Not supported",.sub_options=&readonly,.sub_count=1},
        {.label="Photo Calibration",.kind=PILOT_UI_OPT_SUBMENU,.action_text="Not supported",.sub_options=&readonly,.sub_count=1},
        {.label="Reference Chart",.kind=PILOT_UI_OPT_SUBMENU,.action_text="Chart only"},
        {.label="Adjust Colors",.kind=PILOT_UI_OPT_SUBMENU},{.label="Save Profile"},
        {.label="More Options",.kind=PILOT_UI_OPT_SUBMENU}};
    assert(!pilot_ui_register_options_v1("pilot_lcdcal.so",NULL,0));
    assert(!pilot_ui_register_options_v1("pilot_canvas.so",seven,7));
    build_root_page(NULL); resolve_page(&fx_pages[4]);
    assert(fx_rows[4][0].target_page==&g_mod_opt_pages[10] && !strcmp(fx_rows[4][0].value,"Chart only"));
    g_saved_root_item=PILOT_ITEM_ID_BASE+4;
    g_active_page=resolve_page(&g_mod_opt_pages[10]);
    assert(g_active_page->component_count==7 && !strcmp(g_active_page->title,"LCD Calibration"));
    assert(!strcmp(g_active_page->components[1].value,"Not supported"));
    g_opt_sub_depth=1; g_opt_sub_opts[0]=&readonly; g_opt_sub_counts[0]=1;
    g_active_page=resolve_page(&g_mod_opt_pages[10]);
    assert(pilot_handle_opt_list_click(NULL,0) && !readonly.value);
    static const char *const confirm[]={"Cancel","Reset draft"};
    PilotUiOption reset_lcd={.label="Restore Defaults",.kind=PILOT_UI_OPT_ENUM,.choices=confirm,.choice_count=2};
    g_opt_sub_opts[0]=&reset_lcd;
    g_active_page=resolve_page(&g_mod_opt_pages[10]);
    assert(!strcmp(g_active_page->components[0].value,"Confirm...") && !reset_lcd.value);
    fx_return_from_options(10);
    assert(g_return_list_page==&fx_pages[4] && g_return_list_item==PILOT_ITEM_ID_BASE);
    g_opt_sub_depth=0; g_saved_root_item=PILOT_ITEM_ID_BASE+FX_SETTINGS;
    assert(resolve_page(&g_mod_opt_pages[10])->component_count==8);
    assert(!pilot_ui_register_options_v1("pilot_lcdcal.so",seven,7));
    assert(fx_lcd_page(9)); seven[2].label="Unrelated"; assert(!fx_lcd_page(9));
    puts("OK: seven-row LCD shortcut, explicit unsupported scope, legacy and module management");
    puts("OK: LCD native picker, failed open leaves value intact, final RGB row selected");
    puts("OK: LCDCal conditional subpage, layout order and return focus");
    puts("OK: v2 settings links, video reset, Grid picker and native module order");
    puts("OK: 16-module SDB manifest, last detail, snapshot, language and reload");
    puts("OK: layout DSO, compact rows, i18n, reordered picker/reset/back, reload and fallback");
    puts("OK: localized wireless rows and unknown-label refusal");
    puts("OK: nine groups, full diagnostics, ADC14 diagnostics only, USB SSD controls, photo SSD, picker, reset, language and module management");
}
