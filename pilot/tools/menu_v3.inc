/* FX30: the view never changes manifest order or copies registered options. */
enum { FX_SETTINGS=8, FX_MANAGE=9, FX_GROUPS=9, FX_ROWS=16 };
_Static_assert(PILOT_LIST_ITEMS_MAX >= FX_GROUPS,"Pilot list too small");
typedef struct { const char *en,*zh,*module,*key; } FxRow;
typedef struct { const char *en,*zh; FxRow rows[FX_ROWS]; } FxGroup;
#define FX_OPT(en,zh,m,k) {en,zh,"pilot_" #m ".so",k}
#define FX_WAIT(en,zh) {en,zh,NULL,NULL}
static const FxGroup fx_groups[FX_GROUPS]={
    {"01  Video Settings","01  视频设置",{
        FX_OPT("Video Mode","视频模式",videomodel,"Video Mode"),
        FX_OPT("Remember Video Mode","记住视频模式",videomodel,"Remember Video Mode"),
        FX_OPT("Auto Restore","自动恢复",videomodel,"Auto Restore"),
        FX_OPT("Reset Video Mode","重置视频模式",videomodel,"Video Mode"),
        FX_OPT("SSD Recording Status","SSD 外录状态",usbssd,"USB SSD Record"),
        FX_OPT("USB Role and Disk","USB 角色与磁盘",usbssd,"USB SSD Status"),
        FX_OPT("SSD Details","SSD 设备信息",usbssd,"USB SSD Disk"),
        FX_OPT("SSD Transport","SSD 传输链路",usbssd,"USB SSD Transport"),
        FX_OPT("SSD Host Preference","SSD 主机偏好",usbssd,"USB SSD Host Mode"),
        FX_OPT("Request Role Once (LAB)","单次请求角色（实验）",usbssd,"USB SSD Apply LAB"),
        FX_OPT("USB VBUS Status","USB 供电状态",usbssd,"USB SSD VBUS"),
        FX_OPT("USB Bus Enumeration","USB 总线枚举",usbssd,"USB SSD Bus"),
        FX_OPT("SSD Preflight","外录预检",usbssd,"USB SSD Preflight")}},
    {"02  Creative Looks","02  创意外观",{
        FX_OPT("Creative Look","创意外观",looks,"Creative Look"),
        FX_OPT("Check Look State","检查外观状态",looks,"Check Look State"),
        FX_OPT("Restore Original","恢复原厂",looks,"Restore Original Look")}},
    {"03  Monitoring","03  监看工具",{
        FX_OPT("OPD Scope","测光示波器",monitor,"OPD Scope"),
        FX_OPT("OPD Curve","测光曲线",monitor,"OPD Curve"),
        FX_OPT("OPD Source","OPD 数据源",monitor,"OPD Source"),
        FX_OPT("Temperature Display","温度显示",checks,"Temperature Display")}},
    {"04  Photography","04  照片功能",{
        FX_OPT("Pre-Capture","预拍摄",precapture,"Pre-Capture"), FX_OPT("Pre-Capture Duration","预拍摄时长",precapture,"Pre-Capture Duration"),
        FX_OPT("Pre-Capture Status","预拍摄状态",precapture,"Pre-Capture Status"),
        FX_OPT("ADC14 Status","ADC14 状态",checks,"ADC14 Selector Status")}},
    {"05  Playback and Display","05  回放与显示",{
        FX_OPT("3:2 Playback","3:2 回放",playback,"3:2 Playback"),
        FX_OPT("Playback Status","回放状态",playback,"Playback Status"),
        FX_WAIT("Display Recovery","显示恢复")}},
    {"06  Cooling","06  散热管理",{
        FX_OPT("Fan Policy","风扇策略",fan,"Still Fan"),
        FX_OPT("Sensor Temperature","传感器温度",checks,"Sensor Temperature"), FX_WAIT("Body Temperature","机身温度"),
        FX_OPT("Battery Temperature","电池温度",checks,"Battery Temperature"), FX_OPT("Peak Temperature","峰值温度",checks,"Sampled Peak")}},
    {"07  Wireless Debug","07  无线调试",{
        FX_OPT("Remote Shell","远程 Shell",sdb,"Remote Shell"),
        FX_OPT("Debug Exec","调试执行",sdb,"Debug Exec"),
        FX_OPT("Remote Reboot","远程重启",sdb,"Remote Reboot"),
        FX_OPT("Wi-Fi Configuration","Wi-Fi 配置",sdb,"WiFi Configuration"),
        FX_OPT("Restart Camera","重启相机",sdb,"Restart Camera")}},
    {"08  System Diagnostics","08  系统诊断",{
        FX_OPT("Video Pipeline","视频管线",videomodel,"Video Pipeline"),
        FX_OPT("Encoder Status","编码器状态",videomodel,"Encoder Status"),
        FX_OPT("Sensor Status","传感器状态",checks,"Sensor Status"),
        FX_OPT("ADC14 Status","ADC14 状态",checks,"ADC14 Selector Status"),
        FX_OPT("RAW Menu Slot","RAW 菜单槽位",checks,"RAW Menu Slot"),
        FX_OPT("CP Communication","CP 通信",checks,"CP UIPC Bridge"),
        FX_OPT("CP Probe","CP 探测",checks,"CP UIPC Probe"),
        FX_OPT("ADC14 Echo Test","ADC14 回写测试",checks,"ADC14 Echo Write Test"),
        FX_OPT("LCD Calibration Table","液晶屏校色表",checks,"LCD Calibration Table"),
        FX_OPT("SDB Diagnostics","SDB 诊断",checks,"SDB Diagnostics"),
        FX_OPT("Highest Thermal Zone","最高温区",checks,"Temperature (Highest Zone)"),
        FX_OPT("Next Thermal Zone","下一温区",checks,"Next Thermal Zone"),
        FX_OPT("Sampled Peak","采样峰值",checks,"Sampled Peak"),
        FX_OPT("Export Logs","导出日志",menu_ui,"Export Logs"),
        FX_OPT("USB Host Status","USB 主机状态",usb_storage,"USB Host Status"),
        FX_OPT("USB Disk Status","USB 硬盘状态",usb_storage,"USB Disk Status")}},
    {"09  Pilot Settings","09  Pilot 设置",{
        FX_OPT("Language","语言",menu_ui,"Language"), FX_OPT("Startup Notification","启动通知",menu_ui,"Startup Notification"),
        FX_OPT("OSD Notification","屏幕通知",menu_ui,"OSD Notification"), FX_WAIT("Module Management","模块管理"),
        FX_OPT("Reset Settings","重置设置",menu_ui,"Reset Settings"),
        FX_WAIT("About Pilot","关于 Pilot")}},
};
#undef FX_OPT
#undef FX_WAIT
static PilotUiPage fx_pages[FX_GROUPS+1];
static PilotUiComponent fx_rows[FX_GROUPS+1][PILOT_LIST_ITEMS_MAX];
static void format_option_list_value(char *,size_t,const char *,const PilotUiOption *);
static size_t fx_owner(const char *module)
{
    for(size_t i=0;module && i<g_mod_count && i+1<PILOT_LIST_ITEMS_MAX;i++)
        if(!strcmp(module,g_mod_names[i])) return i;
    return SIZE_MAX;
}
static PilotUiOption *fx_find(const FxRow *row,size_t owner)
{
    if(owner>=g_mod_count || !row->key) return NULL;
    if(!strcmp(row->module,"pilot_menu_ui.so")) {
        if(!strcmp(row->key,"Export Logs")) return &fx_export;
        if(!strcmp(row->key,"Language")) return &g_menu_ui_options[0];
        for(size_t i=0;i<3;i++) if(!strcmp(row->key,fx_prefs[i].label)) return &fx_prefs[i];
        return NULL;
    }
    PilotModOptReg *reg=find_module_opt_reg(row->module);
    if(reg && reg->options) for(size_t k=0;k<reg->count;k++) {
        PilotUiOption *opt=&reg->options[k];
        if(!opt->label || opt->kind==PILOT_UI_OPT_SUBMENU) continue;
        /* SDB's legacy registration fallback stores the startup language. */
        const char *key=opt->label;
        if(!strcmp(row->module,"pilot_sdb.so")) key=fx30_menu_text(row->module,key,0);
        if(!strcmp(row->key,key)) return opt;
    }
    return NULL;
}
/* Skip both LAB controls together on normal builds. Rendering and dispatch
 * must agree even when an older SSD module lacks the new diagnostic tail. */
static const FxRow *fx_visible_row(size_t group,size_t n)
{
    const FxRow *rows=fx_groups[group].rows;
    if(group==0 && n>=8 && n<FX_ROWS-2 && !fx_find(&rows[8],fx_owner(rows[8].module))) n+=2;
    return &rows[n];
}
/* Match primary categories, leaving auxiliary modules in manifest order.
 * A visible position is never a module index, including on Back. */
static size_t fx_manage_row[PILOT_LIST_ITEMS_MAX];
static size_t fx_manage_rank(const char *name)
{
    static const char *const order[]={
        "pilot_videomodel.so","pilot_looks.so","pilot_playback.so","pilot_fan.so",
        "pilot_sdb.so","pilot_checks.so","pilot_raw.so","pilot_burst.so",
        "pilot_cardspeed.so","pilot_monitor.so","pilot_precapture.so","pilot_usb_storage.so",
        "pilot_usbssd.so","pilot_menu_ui.so","pilot_fwverify.so"
    };
    size_t rank=0;
    while(rank<sizeof order/sizeof *order && strcmp(name,order[rank])) ++rank;
    return rank;
}
static const PilotUiPage *fx_build(void *user)
{
    size_t id=(uintptr_t)user;
    if(id>FX_MANAGE) return &g_pilot_root_page;
    int zh=g_menu_lang==PILOT_LANG_ZH;
    PilotUiPage *page=&fx_pages[id];
    size_t n=0;
    if(id==FX_MANAGE) {
        page->title=zh?"模块管理":"Module Management";
        size_t owners[PILOT_LIST_ITEMS_MAX];
        for(;n<g_mod_count && n+1<PILOT_LIST_ITEMS_MAX;n++) {
            size_t pos=n,rank=fx_manage_rank(g_mod_names[n]);
            while(pos && fx_manage_rank(g_mod_names[owners[pos-1]])>rank) {
                owners[pos]=owners[pos-1];
                --pos;
            }
            owners[pos]=n;
        }
        for(size_t i=0;i<n;i++) {
            size_t owner=owners[i];
            fx_manage_row[owner]=i;
            PilotModOptReg *reg=find_module_opt_reg(g_mod_names[owner]);
            int full=reg && reg->count && !strcmp(g_mod_names[owner],"pilot_checks.so");
            fx_rows[id][i]=(PilotUiComponent){.kind=PILOT_UI_COMP_SUBMENU,.label=g_mod_list_labels[owner],
                .value=g_mod_enabled[owner]?ui_str()->toggle_on:ui_str()->toggle_off,
                .target_page=full?&g_mod_opt_pages[owner]:&g_modules_detail_pages[owner]};
        }
    } else {
        const FxGroup *group=&fx_groups[id];
        page->title=zh?group->zh:group->en;
        for(;n<FX_ROWS && group->rows[n].en;n++) {
            const FxRow *r=fx_visible_row(id,n);
            if(!r->en) break;
            size_t owner=fx_owner(r->module);
            PilotUiComponent *c=&fx_rows[id][n];
            *c=(PilotUiComponent){.kind=PILOT_UI_COMP_TEXT,.label=zh?r->zh:r->en,.value=zh?"不可用":"N/A"};
            if(id==FX_SETTINGS && n==3) c->target_page=&fx_pages[FX_MANAGE];
            else if(id==FX_SETTINGS && n==5) c->target_page=&g_pilot_version_page;
            else if(owner<g_mod_count && !r->key) c->target_page=&g_modules_detail_pages[owner];
            if(c->target_page) {
                c->kind=PILOT_UI_COMP_SUBMENU;
                c->value=owner<g_mod_count?(g_mod_enabled[owner]?ui_str()->toggle_on:ui_str()->toggle_off):NULL;
                continue;
            }
            PilotUiOption *opt=fx_find(r,owner);
            /* Optional tails never shift existing row IDs or picker callbacks. */
            if(!opt && r->module && (!strcmp(r->module,"pilot_usb_storage.so") ||
               !strcmp(r->module,"pilot_usbssd.so"))) break;
            if(!opt) continue;
            c->kind=PILOT_UI_COMP_TOGGLE;
            if(id==0 && n==3) { c->value=zh?"标准模式":"Standard"; continue; }
            format_option_list_value(g_mod_opt_values[owner][n],sizeof g_mod_opt_values[owner][n],r->module,opt);
            c->value=g_mod_opt_values[owner][n];
        }
    }
    page->component_count=n;
    return page;
}
static size_t fx30_sort_root(size_t count)
{
    (void)count;
    for(size_t i=0;i<=FX_MANAGE;i++) {
        fx_pages[i]=(PilotUiPage){.kind=PILOT_UI_PAGE_LIST,.components=fx_rows[i],
            .build_dynamic=fx_build,.user_data=(void *)(uintptr_t)i};
        if(i<FX_GROUPS) g_root_components[i]=(PilotUiComponent){.kind=PILOT_UI_COMP_SUBMENU,
            .label=g_menu_lang==PILOT_LANG_ZH?fx_groups[i].zh:fx_groups[i].en,.target_page=&fx_pages[i]};
    }
    return FX_GROUPS;
}
static int fx_category(const PilotUiPage *page)
{
    return page && page->build_dynamic==fx_build;
}
static void fx30_update_value(size_t idx,const char *value)
{
    if(!g_active_page || idx>=g_mod_count) return;
    PilotUiComponent *rows=NULL;
    if(fx_category(g_active_page)) rows=fx_rows[(uintptr_t)g_active_page->user_data];
    else if(g_active_page==&g_mod_opt_pages[idx]) rows=g_mod_opt_comps[idx];
    if(!rows) return;
    for(size_t r=0;r<g_active_page->component_count;r++)
        if(rows[r].target_page==&g_modules_detail_pages[idx] || rows[r].target_page==&g_mod_opt_pages[idx])
            rows[r].value=g_list_val_strings[r]=value;
}
