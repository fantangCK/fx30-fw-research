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
int main(void) {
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
        "pilot_playback.so","pilot_looks.so","pilot_fwverify.so","pilot_raw.so",
        "pilot_burst.so","pilot_fan.so","pilot_cardspeed.so","pilot_monitor.so","pilot_precapture.so"};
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
        {.label="Temperature Display",.kind=PILOT_UI_OPT_ACTION,.on_change=change}};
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
    assert(root->component_count==9);
    size_t counts[]={4,3,4,4,3,5,5,14,6};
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
    assert(pilot_handle_opt_list_click(NULL,3) && called==&checks[1]);
    assert(pilot_handle_opt_list_click(NULL,0) && called==&precapture[0]);
    assert(pilot_handle_opt_list_click(NULL,2) && called==&precapture[2]);
    g_active_page=resolve_page(&fx_pages[7]);
    assert(pilot_handle_opt_list_click(NULL,3) && called==&checks[1] && checks[1].value==2);
    g_active_page=resolve_page(&fx_pages[5]);
    assert(pilot_handle_opt_list_click(NULL,4) && called==checks);
    g_pilot_2a7_mod_idx=8; g_pilot_2a7_row_idx=0; pilot_2a7_apply_selection(0);
    assert(called==&fan && fan.value==1);
    g_active_page=resolve_page(&fx_pages[0]);
    pilot_2a7_apply_selection(1); assert(!video[0].value);
    g_pilot_2a7_mod_idx=2; pilot_2a7_apply_selection(1); assert(video[0].value==1);
    assert(pilot_handle_opt_list_click(NULL,3) && !video[0].value && called==&video[0]);
    assert(resolve_page(fx_rows[FX_SETTINGS][3].target_page)->component_count==g_mod_count);
    const size_t expected[]={2,4,3,8,1,6,7,9,10,11,0,5};
    for(size_t i=0;i<g_mod_count;i++) {
        size_t owner=expected[i];
        assert(fx_manage_row[owner]==i);
        assert(fx_rows[FX_MANAGE][i].target_page==(owner==1?&g_mod_opt_pages[owner]:&g_modules_detail_pages[owner]));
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
    const char *osd_messages[]={"No OPD source","Waiting for OPD","No still source / writer"};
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
    assert(resolve_page(&fx_pages[3])->component_count==4);
    strcpy(g_mod_names[g_mod_count],"pilot_usb_storage.so");
    g_mod_enabled[g_mod_count++]=1;
    PilotUiOption usb[]={
        {.label="USB Host Status",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="USB Disk Status",.kind=PILOT_UI_OPT_ACTION,.on_change=change}};
    assert(!pilot_ui_register_options_v1("pilot_usb_storage.so",usb,2));
    g_active_page=resolve_page(&fx_pages[7]);
    assert(g_active_page->component_count==16);
    for(size_t i=0;i<2;i++) assert(pilot_handle_opt_list_click(NULL,14+i) && called==&usb[i]);
    assert(!strcmp(fx30_menu_text("pilot_usb_storage.so","Mounted RW",1),"已读写挂载"));
    strcpy(g_mod_names[g_mod_count],"pilot_usbssd.so");
    g_mod_enabled[g_mod_count++]=1;
    PilotUiOption ssd[]={
        {.label="USB SSD Record",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="USB SSD Status",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="USB SSD Disk",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
        {.label="USB SSD Transport",.kind=PILOT_UI_OPT_ACTION,.on_change=change}};
    assert(!pilot_ui_register_options_v1("pilot_usbssd.so",ssd,4));
    g_active_page=resolve_page(&fx_pages[0]);
    assert(g_active_page->component_count==8);
    for(size_t i=0;i<4;i++) assert(pilot_handle_opt_list_click(NULL,4+i) && called==&ssd[i]);
    PilotUiOption lab[6]; memcpy(lab,ssd,sizeof ssd);
    lab[4]=(PilotUiOption){.label="USB SSD Host Mode",.kind=PILOT_UI_OPT_BOOL,.on_change=change};
    lab[5]=(PilotUiOption){.label="USB SSD Apply LAB",.kind=PILOT_UI_OPT_ACTION,.on_change=change};
    assert(!pilot_ui_register_options_v1("pilot_usbssd.so",lab,6));
    g_active_page=resolve_page(&fx_pages[0]);
    assert(g_active_page->component_count==10);
    assert(pilot_handle_opt_list_click(NULL,9) && called==&lab[5]);
    for(size_t base=4;base<=6;base+=2) {
        static PilotUiOption extended[9];
        memcpy(extended,lab,base*sizeof(*lab));
        const char *keys[]={"USB SSD VBUS","USB SSD Bus","USB SSD Preflight"};
        for(size_t i=0;i<3;i++) extended[base+i]=(PilotUiOption){.label=keys[i],.kind=PILOT_UI_OPT_ACTION,.on_change=change};
        assert(!pilot_ui_register_options_v1("pilot_usbssd.so",extended,base+3));
        g_active_page=resolve_page(&fx_pages[0]);
        assert(g_active_page->component_count==base+7);
        for(size_t i=0;i<3;i++) assert(pilot_handle_opt_list_click(NULL,4+base+i) && called==&extended[base+i]);
    }
    assert(!strcmp(fx30_menu_text("pilot_monitor.so","No OPD source",1),"无 OPD 数据源"));
    assert(!strcmp(fx30_menu_text("pilot_precapture.so","No still source / writer",1),"未接入照片源或写入端"));
    puts("OK: localized wireless rows and unknown-label refusal");
    puts("OK: nine groups, full diagnostics, shared ADC14, picker, reset, language and module management");
}
