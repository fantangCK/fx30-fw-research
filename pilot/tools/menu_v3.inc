#include "fx_layout.h"
/* FX30: the view never changes manifest order or copies registered options. */
enum { FX_SETTINGS=8, FX_MANAGE=9, FX_GROUPS=9, FX_ROWS=FX_LAYOUT_ITEMS };
_Static_assert(PILOT_LIST_ITEMS_MAX >= FX_GROUPS,"Pilot list too small");
typedef struct { const char *en,*zh,*module,*key; } FxRow;
typedef struct { const char *en,*zh; FxRow rows[FX_ROWS]; } FxGroup;
#define FX_OPT(en,zh,m,k) {en,zh,"pilot_" #m ".so",k}
#define FX_WAIT(en,zh) {en,zh,NULL,NULL}
static const FxGroup fx_groups[FX_GROUPS]={
    {"Video Settings","视频设置",{
        FX_OPT("Video Mode","视频模式",videomodel,"Video Mode"),
        FX_OPT("Remember Video Mode","记住视频模式",videomodel,"Remember Video Mode"),
        FX_OPT("Auto Restore","自动恢复",videomodel,"Auto Restore"),
        FX_OPT("Reset Video Mode","重置视频模式",videomodel,"Video Mode"),
        FX_OPT("USB SSD Record","SSD 外录开关",usbssd,"USB SSD Record"),
        FX_OPT("USB SSD Slot","SSD 槽位",usbssd,"USB SSD Slot"),
        FX_OPT("USB SSD Eject","弹出 SSD",usbssd,"USB SSD Eject")}},
    {"Creative Looks","创意外观",{
        FX_OPT("Creative Look","创意外观",looks,"Creative Look"),
        FX_OPT("Check Look State","检查外观状态",looks,"Check Look State"),
        FX_OPT("Restore Original","恢复原厂",looks,"Restore Original Look")}},
    {"Monitoring","监看工具",{
        FX_OPT("OPD Scope","测光示波器",monitor,"OPD Scope"),
        FX_OPT("OPD Curve","测光曲线",monitor,"OPD Curve"),
        FX_OPT("OPD Source","OPD 数据源",monitor,"OPD Source"),
        FX_OPT("Temperature Display","温度显示",checks,"Temperature Display"),
        FX_OPT("Composition","构图辅助",grid,NULL)}},
    {"Photography","照片功能",{
        FX_OPT("Pre-Capture","预拍摄",precapture,"Pre-Capture"), FX_OPT("Pre-Capture Duration","预拍摄时长",precapture,"Pre-Capture Duration"),
        FX_OPT("Pre-Capture Status","预拍摄状态",precapture,"Pre-Capture Status"),
        FX_OPT("Save Photos to SSD","照片外存",usbssd,"USB SSD Photo")}},
    {"Playback and Display","回放与显示",{
        FX_OPT("3:2 Playback","3:2 回放",playback,"3:2 Playback"),
        FX_OPT("Playback Status","回放状态",playback,"Playback Status"),
        FX_WAIT("Display Recovery","显示恢复"),
        FX_OPT("LCD Calibration","LCD 校色",lcdcal,NULL)}},
    {"Cooling","散热管理",{
        FX_OPT("Fan Policy","风扇策略",fan,"Still Fan"),
        FX_OPT("Sensor Temperature","传感器温度",checks,"Sensor Temperature"), FX_OPT("Body Temperature","机身温度",checks,"UPM Box Temperature"),
        FX_OPT("Battery Temperature","电池温度",checks,"Battery Temperature"), FX_OPT("Peak Temperature","峰值温度",checks,"Sampled Peak")}},
    {"Wireless Debug","无线调试",{
        FX_OPT("Remote Shell","远程 Shell",sdb,"Remote Shell"),
        FX_OPT("Debug Exec","调试执行",sdb,"Debug Exec"),
        FX_OPT("Remote Reboot","远程重启",sdb,"Remote Reboot"),
        FX_OPT("Wi-Fi Configuration","Wi-Fi 配置",sdb,"WiFi Configuration"),
        FX_OPT("Restart Camera","重启相机",sdb,"Restart Camera")}},
    {"System Diagnostics","系统诊断",{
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
        FX_OPT("USB Host Status","USB 主机状态",usbssd,"USB Host Status"),
        FX_OPT("USB Disk Status","USB 硬盘状态",usbssd,"USB Disk Status")}},
    {"Pilot Settings","Pilot 设置",{
        FX_OPT("Language","语言",menu_ui,"Language"), FX_OPT("Startup Notification","启动通知",menu_ui,"Startup Notification"),
        FX_OPT("OSD Notification","屏幕通知",menu_ui,"OSD Notification"), FX_WAIT("Module Management","模块管理"),
        FX_OPT("Reset Settings","重置设置",menu_ui,"Reset Settings"),
        FX_WAIT("About Pilot","关于 Pilot"),
        FX_OPT("Reload Layout","重载菜单布局",menu_layout,"Reload Layout"),
        FX_OPT("Default Layout","临时恢复默认布局",menu_layout,"Default Layout")}},
};
#undef FX_OPT
#undef FX_WAIT
static PilotUiPage fx_pages[FX_GROUPS+1];
static PilotUiComponent fx_rows[FX_GROUPS+1][PILOT_LIST_ITEMS_MAX];
static void format_option_list_value(char *,size_t,const char *,const PilotUiOption *);
static size_t fx_owner(const char *module)
{
    for(size_t i=0;module && i<g_mod_count && i<PILOT_LIST_ITEMS_MAX;i++)
        if(!strcmp(module,g_mod_names[i])) return i;
    return SIZE_MAX;
}
/* One logical layout row, two mutually exclusive package variants. */
static int fx_canvas_has_lcdcal(const PilotModOptReg *reg)
{
    if(!reg || !reg->options || (reg->count!=6 && reg->count!=7)) return 0;
    const PilotUiOption *o=reg->options;
    if(reg->count==6) return o[0].label && o[1].label && o[5].label &&
        !strcmp(o[0].label,"Profile") && !strcmp(o[1].label,"Reference Chart") && !strcmp(o[5].label,"Preview Status");
    static const char *const keys[]={"Profile","Live View Calibration","Photo Calibration",
        "Reference Chart","Adjust Colors","Save Profile","More Options"};
    for(size_t i=0;i<reg->count;i++) if(!o[i].label || strcmp(o[i].label,keys[i])) return 0;
    return 1;
}
static int fx_lcd_page(size_t owner)
{
    return owner<g_mod_count && (!strcmp(g_mod_names[owner],"pilot_lcdcal.so") ||
        !strcmp(g_mod_names[owner],"pilot_canvas.so")) &&
        fx_canvas_has_lcdcal(find_module_opt_reg(g_mod_names[owner]));
}
static const char *fx_row_module(const FxRow *row)
{
    if(row==&fx_groups[4].rows[3]) {
        PilotModOptReg *reg=find_module_opt_reg(row->module);
        if((fx_owner(row->module)>=g_mod_count || !reg || !reg->count) &&
           fx_canvas_has_lcdcal(find_module_opt_reg("pilot_canvas.so"))) return "pilot_canvas.so";
    }
    return row->module;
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
/* Only snapshot layout at the root. Never change a picker's source under it. */
_Static_assert((int)FX_GROUPS==(int)FX_LAYOUT_GROUPS && FX_ROWS<=PILOT_LIST_ITEMS_MAX,"layout capacity");
static FxLayout fx_layout;
static size_t fx_manage_row[PILOT_LIST_ITEMS_MAX],fx_root_order[FX_GROUPS],fx_root_count;
static size_t fx_source[FX_GROUPS][FX_ROWS];
static char fx_titles[FX_GROUPS][80];
static const FxRow *fx_visible_row(size_t group,size_t n)
{
    return &fx_groups[group].rows[fx_source[group][n]];
}
/* Stable insertion: unlisted items retain their relative order. */
static void fx_insert(size_t *indices,size_t *ranks,size_t n,size_t index,size_t rank)
{
    while(n && ranks[n-1]>rank) {
        indices[n]=indices[n-1]; ranks[n]=ranks[n-1]; --n;
    }
    indices[n]=index; ranks[n]=rank;
}
/* Native module arrays remain intact. Only the four local Grid pages have
 * a display permutation. Never apply one to a legacy or unknown page. */
static size_t fx_option_source(size_t owner,const PilotUiOption *opts,size_t count,size_t row)
{
    if(owner>=g_mod_count || strcmp(g_mod_names[owner],"pilot_grid.so") || !opts || !count ||
       row>=count || count>FX_LAYOUT_ITEMS || !opts[0].label) return row;
    static const struct { const char *first; size_t count,page; } pages[]={
        {"Reference Area",6,FX_GRID_MAIN},{"Frame",4,FX_GRID_FRAMING},
        {"Line Color",3,FX_GRID_STYLE},{"Profile",6,FX_GRID_PRESETS}
    };
    for(size_t i=0;i<sizeof pages/sizeof *pages;i++) {
        if(count!=pages[i].count || strcmp(opts[0].label,pages[i].first)) continue;
        size_t indices[FX_LAYOUT_ITEMS],ranks[FX_LAYOUT_ITEMS];
        for(size_t k=0;k<count;k++) {
            unsigned rank=fx_layout.items[pages[i].page][k];
            fx_insert(indices,ranks,k,k,rank?rank:SIZE_MAX);
        }
        return indices[row];
    }
    return row;
}
static size_t fx_settings_manage_row(void)
{
    for(size_t i=0;i<fx_pages[FX_SETTINGS].component_count;i++)
        if(fx_source[FX_SETTINGS][i]==3) return i;
    return 3;
}
static size_t fx_prepare_rows(size_t group)
{
    size_t n=0,ranks[FX_ROWS];
    const FxRow *rows=fx_groups[group].rows;
    for(size_t i=0;i<FX_ROWS && rows[i].en;i++) {
        const FxRow *r=rows+i;
        if(fx_layout.items[group][i]==FX_LAYOUT_HIDDEN) continue;
        const char *module=fx_row_module(r);
        size_t owner=fx_owner(module);
        if(module && !r->key) {
            PilotModOptReg *reg=owner<g_mod_count?find_module_opt_reg(module):NULL;
            if(!reg || !reg->count) continue;
        } else if(!fx_find(r,owner)) {
            if(group==FX_SETTINGS) { if(i>=6) continue; }
            else if(fx_layout.compact || (r->module && !strcmp(r->module,"pilot_usbssd.so"))) continue;
        }
        unsigned m=fx_module_id(r->module);
        size_t rank=m<FX_LAYOUT_MODULES?fx_layout.rows[group][m]:0;
        unsigned item=fx_layout.items[group][i];
        if(item) rank=item;
        else if(rank) rank+=FX_LAYOUT_ITEMS;
        fx_insert(fx_source[group],ranks,n++,i,rank?rank:SIZE_MAX);
    }
    return n;
}
/* The pinned FX30 SDK stores 16 modules but has only 16 visible rows.
 * Match upstream: 15 fit with Version, otherwise 14 per page plus navigation. */
enum { FX_PER_PAGE=PILOT_LIST_ITEMS_MAX-2 };
static size_t fx_page_index,fx_page_count;
static char fx_page_title[80];
static void fx_refresh_titles(void)
{
    if(!fx_root_count) {
        int zh=g_menu_lang==PILOT_LANG_ZH;
        g_root_components[0].label=fx_page_index?(zh?"上一页":"Previous Page"):ui_str()->version_title;
        if(fx_page_index+1<fx_page_count)
            g_root_components[FX_PER_PAGE+1].label=zh?"下一页":"Next Page";
        return;
    }
    for(size_t i=0;i<fx_root_count;i++) {
        size_t id=fx_root_order[i];
        snprintf(fx_titles[id],sizeof fx_titles[id],"%02u  %s",(unsigned)i+1,
                 g_menu_lang==PILOT_LANG_ZH?fx_groups[id].zh:fx_groups[id].en);
    }
}
static size_t fx_saved_group(void)
{
    size_t pos=g_saved_root_item-PILOT_ITEM_ID_BASE;
    return pos<fx_root_count?fx_root_order[pos]:SIZE_MAX;
}
static void fx_return_from_options(size_t owner)
{
    if(!fx_root_count || owner>=PILOT_LIST_ITEMS_MAX) return;
    size_t group=fx_saved_group();
    if(group<FX_GROUPS) for(size_t i=0;i<fx_pages[group].component_count;i++) {
        if(fx_rows[group][i].target_page!=&g_mod_opt_pages[owner]) continue;
        g_return_list_page=&fx_pages[group];
        g_return_list_item=PILOT_ITEM_ID_BASE+(uint32_t)i;
        return;
    }
    g_return_list_page=&fx_pages[FX_MANAGE];
    g_return_list_item=PILOT_ITEM_ID_BASE+(uint32_t)fx_manage_row[owner];
}
static PilotUiComponent fx_module_row(size_t owner)
{
    PilotModOptReg *reg=find_module_opt_reg(g_mod_names[owner]);
    const char *label=g_mod_list_labels[owner];
    if(!strcmp(g_mod_names[owner],"pilot_canvas.so") && fx_canvas_has_lcdcal(reg))
        label=g_menu_lang==PILOT_LANG_ZH?"取景画布 / LCD 校色":"Canvas / LCD Calibration";
    else if(!strcmp(g_mod_names[owner],"pilot_lcdcal.so") && fx_canvas_has_lcdcal(reg))
        label=g_menu_lang==PILOT_LANG_ZH?"LCD 校色":"LCD Calibration";
    return (PilotUiComponent){.kind=PILOT_UI_COMP_SUBMENU,.label=label,
        .value=g_mod_enabled[owner]?ui_str()->toggle_on:ui_str()->toggle_off,
        .target_page=(reg && reg->options && reg->count)?&g_mod_opt_pages[owner]:&g_modules_detail_pages[owner]};
}
static size_t fx_native_root(size_t count)
{
    fx_page_count=count<PILOT_LIST_ITEMS_MAX?1:(count+FX_PER_PAGE-1)/FX_PER_PAGE;
    if(fx_page_index>=fx_page_count) fx_page_index=0;
    size_t first=fx_page_index*FX_PER_PAGE, n=1;
    g_root_components[0]=(PilotUiComponent){.kind=PILOT_UI_COMP_SUBMENU,
        .value=fx_page_index?"<":NULL,.target_page=fx_page_index?NULL:&g_pilot_version_page};
    size_t end=fx_page_index+1<fx_page_count?first+FX_PER_PAGE:count;
    for(size_t i=first;i<end;i++) g_root_components[n++]=fx_module_row(i);
    if(end<count) g_root_components[n++]=(PilotUiComponent){.kind=PILOT_UI_COMP_SUBMENU,.value=">"};
    if(fx_page_count>1) {
        snprintf(fx_page_title,sizeof fx_page_title,"%.63s (%u/%u)",g_menu_title,
                 (unsigned)fx_page_index+1,(unsigned)fx_page_count);
        g_pilot_root_page.title=fx_page_title;
    }
    fx_refresh_titles();
    return n;
}
static int fx_turn_root(size_t row)
{
    if(fx_root_count || fx_page_count<2) return 0;
    if(!row && fx_page_index) --fx_page_index;
    else if(row==FX_PER_PAGE+1 && fx_page_index+1<fx_page_count) ++fx_page_index;
    else return 0;
    g_saved_root_item=PILOT_ITEM_ID_BASE;
    return 1;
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
        size_t owners[PILOT_LIST_ITEMS_MAX],ranks[PILOT_LIST_ITEMS_MAX];
        for(;n<g_mod_count && n<PILOT_LIST_ITEMS_MAX;n++) {
            unsigned m=fx_module_id(g_mod_names[n]);
            size_t rank=m<FX_LAYOUT_MODULES?fx_layout.modules[m]:0;
            fx_insert(owners,ranks,n,n,rank?rank:FX_LAYOUT_MODULES+1+m);
        }
        for(size_t i=0;i<n;i++) {
            size_t owner=owners[i];
            fx_manage_row[owner]=i;
            fx_rows[id][i]=fx_module_row(owner);
        }
    } else {
        page->title=fx_titles[id];
        size_t count=fx_prepare_rows(id);
        for(;n<count;n++) {
            const FxRow *r=fx_visible_row(id,n);
            const char *module=fx_row_module(r);
            size_t owner=fx_owner(module);
            PilotUiComponent *c=&fx_rows[id][n];
            *c=(PilotUiComponent){.kind=PILOT_UI_COMP_TEXT,.label=zh?r->zh:r->en,.value=zh?"不可用":"N/A"};
            if(r->module && !r->key) {
                c->target_page=&g_mod_opt_pages[owner];
            } else if(id==FX_SETTINGS && r==&fx_groups[FX_SETTINGS].rows[3]) c->target_page=&fx_pages[FX_MANAGE];
            else if(id==FX_SETTINGS && r==&fx_groups[FX_SETTINGS].rows[5]) c->target_page=&g_pilot_version_page;
            if(c->target_page) {
                c->kind=PILOT_UI_COMP_SUBMENU;
                /* A registered subpage does not imply an active overlay. */
                if(r->module && !r->key) {
                    PilotUiOption *state=fx_find(&(FxRow){.module=module,.key=id==2?"Grid Status":"Preview Status"},owner);
                    if(!state && id==4 && fx_lcd_page(owner)) {
                        PilotModOptReg *reg=find_module_opt_reg(module);
                        state=reg->options+(reg->count==7?3:5);
                    }
                    c->value=state && state->action_text ? fx30_menu_text(module,state->action_text,zh) : NULL;
                } else c->value=owner<g_mod_count?(g_mod_enabled[owner]?ui_str()->toggle_on:ui_str()->toggle_off):NULL;
                continue;
            }
            PilotUiOption *opt=fx_find(r,owner);
            if(!opt) continue;
            c->kind=PILOT_UI_COMP_TOGGLE;
            if(r==&fx_groups[0].rows[3]) { c->value=zh?"标准模式":"Standard"; continue; }
            format_option_list_value(g_mod_opt_values[owner][n],sizeof g_mod_opt_values[owner][n],r->module,opt);
            c->value=g_mod_opt_values[owner][n];
        }
    }
    page->component_count=n;
    return page;
}
static size_t fx30_sort_root(size_t count)
{
    size_t saved=fx_saved_group(),ranks[FX_GROUPS];
    int was_grouped=fx_root_count!=0;
    size_t owner=fx_owner("pilot_menu_layout.so");
    fx_layout=(FxLayout){0};
    if(owner<g_mod_count && g_mod_enabled[owner] && find_module_opt_reg("pilot_menu_layout.so")) {
        FxLayoutRead read_layout=(FxLayoutRead)dlsym(RTLD_DEFAULT,"pilot_fx30_menu_layout_v1");
        if(read_layout && !read_layout(&fx_layout,sizeof fx_layout))
            (void)read_layout(&fx_layout,offsetof(FxLayout,items));
    }
    fx_root_count=0;
    g_pilot_root_page.title=g_menu_title;
    /* Missing, disabled, invalid on first load, or Default Layout: no policy. */
    static const FxLayout empty;
    if(!memcmp(&fx_layout,&empty,sizeof empty)) {
        if(was_grouped) g_return_list_item=g_saved_root_item=PILOT_ITEM_ID_BASE;
        return fx_native_root(count);
    }
    fx_page_index=fx_page_count=0;
    for(size_t i=0;i<=FX_MANAGE;i++) {
        fx_pages[i]=(PilotUiPage){.kind=PILOT_UI_PAGE_LIST,.components=fx_rows[i],
            .build_dynamic=fx_build,.user_data=(void *)(uintptr_t)i};
        if(i==FX_MANAGE || (fx_layout.compact && !fx_prepare_rows(i))) continue;
        size_t rank=fx_layout.groups[i];
        fx_insert(fx_root_order,ranks,fx_root_count++,i,rank?rank:SIZE_MAX);
    }
    fx_refresh_titles();
    int returning=g_return_list_pending && g_return_list_page==&g_pilot_root_page;
    if(returning) g_return_list_item=g_saved_root_item=PILOT_ITEM_ID_BASE;
    for(size_t i=0;i<fx_root_count;i++) {
        size_t id=fx_root_order[i];
        g_root_components[i]=(PilotUiComponent){.kind=PILOT_UI_COMP_SUBMENU,
            .label=fx_titles[id],.target_page=&fx_pages[id]};
        if(returning && id==saved) g_return_list_item=g_saved_root_item=PILOT_ITEM_ID_BASE+(uint32_t)i;
    }
    return fx_root_count;
}
static int fx_category(const PilotUiPage *page)
{
    return page && page->build_dynamic==fx_build;
}
static void fx30_update_value(size_t idx,const char *value)
{
    if(idx>=g_mod_count) return;
    if(!fx_root_count) {
        for(size_t r=1;r<g_pilot_root_page.component_count;r++) {
            PilotUiComponent *row=&g_root_components[r];
            if(row->target_page!=&g_modules_detail_pages[idx] && row->target_page!=&g_mod_opt_pages[idx]) continue;
            row->value=value;
            if(g_active_page==&g_pilot_root_page) g_list_val_strings[r]=value;
        }
    }
    if(!g_active_page || g_active_page==&fx_pages[2]) return;
    PilotUiComponent *rows=NULL;
    if(fx_category(g_active_page)) rows=fx_rows[(uintptr_t)g_active_page->user_data];
    else if(g_active_page==&g_mod_opt_pages[idx]) rows=g_mod_opt_comps[idx];
    if(!rows) return;
    for(size_t r=0;r<g_active_page->component_count;r++)
        if(rows[r].target_page==&g_modules_detail_pages[idx] || rows[r].target_page==&g_mod_opt_pages[idx])
            rows[r].value=g_list_val_strings[r]=value;
}

#include "snapshot.h"
__attribute__((visibility("default")))
int pilot_fx30_menu_snapshot_v1(unsigned owner,int option,FxMenuRow *out)
{
    if(!out || owner>=g_mod_count || owner>=PILOT_LIST_ITEMS_MAX || option< -1) return 0;
    const char *name=g_mod_names[owner];
    PilotModOptReg *reg=find_module_opt_reg(name);
    *out=(FxMenuRow){.enabled=!!g_mod_enabled[owner],.registered=reg!=NULL};
    /* Never expose SDB settings, credentials, network addresses or log text. */
    if(reg && reg->options && strcmp(name,"pilot_sdb.so")) out->options=reg->count;
    if(option<0) {
        snprintf(out->label,sizeof out->label,"%s",g_mod_list_labels[owner]);
        return 1;
    }
    if(option>=out->options) return 0;
    const PilotUiOption *opt=reg->options+option;
    const char *label=fx30_menu_text(name,opt->label,g_menu_lang==PILOT_LANG_ZH);
    if(!label) return 0;
    snprintf(out->label,sizeof out->label,"%s",label);
    if(opt->kind!=PILOT_UI_OPT_SUBMENU) format_option_list_value(out->value,sizeof out->value,name,opt);
    return 1;
}
