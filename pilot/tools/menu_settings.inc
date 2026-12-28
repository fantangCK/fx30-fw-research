/* A complete UI preference record; never reset modules or camera settings. */
static _Atomic int fx_boot=1,fx_osd=1;
static int fx_has_settings;
static void fx_clear_notification(void);
static void fx_settings_path(char path[96])
{
    ensure_pilot_drive_letter();
    snprintf(path,96,"%c:/pilot/ui.pref",g_pilot_drive_letter);
}
static void fx_record(char out[64],PilotMenuLang lang,int boot,int osd)
{
    snprintf(out,64,"UI1 lang=%s boot=%d osd=%d\n",k_pilot_lang_codes[lang],boot,osd);
}
static int fx_parse_settings(const char *buf)
{
    char rec[64];
    for(int l=0;l<PILOT_LANG_COUNT;l++) for(int b=0;b<2;b++) for(int o=0;o<2;o++) {
        fx_record(rec,(PilotMenuLang)l,b,o);
        if(strcmp(rec,buf)) continue;
        g_menu_lang=(PilotMenuLang)l; fx_boot=b; fx_osd=o; fx_has_settings=1;
        return 1;
    }
    return 0;
}
static void fx_load_settings(void)
{
    char path[96],buf[80]; fx_settings_path(path);
    if(read_pilot_file_fsys(path,buf,sizeof buf)) (void)fx_parse_settings(buf);
}
static int fx_save_settings(PilotMenuLang lang,int boot,int osd)
{
    char path[96],buf[80],rec[64]; fx_settings_path(path);
    fx_record(rec,lang,boot,osd);
    if(!write_pilot_file_fsys(path,rec,strlen(rec)) ||
       !read_pilot_file_fsys(path,buf,sizeof buf) || strcmp(buf,rec)) {
        ui_log("PILOT_UI_PREF write/readback failed"); return 0;
    }
    fx_has_settings=1; g_menu_lang=lang; fx_boot=boot; fx_osd=osd;
    if(!osd) fx_clear_notification();
    return 1;
}
static void fx_pref_change(PilotUiOption *,void *);
static const char *const fx_reset_choices[]={"Cancel","Reset UI only"};
static PilotUiOption fx_prefs[]={
    {.label="Startup Notification",.kind=PILOT_UI_OPT_BOOL,.value=1,.on_change=fx_pref_change},
    {.label="OSD Notification",.kind=PILOT_UI_OPT_BOOL,.value=1,.on_change=fx_pref_change},
    {.label="Reset Settings",.kind=PILOT_UI_OPT_ENUM,.choices=fx_reset_choices,.choice_count=2,.on_change=fx_pref_change}
};
static void fx_sync_prefs(void)
{
    fx_prefs[0].value=fx_boot; fx_prefs[1].value=fx_osd; fx_prefs[2].value=0;
}
/* Local snapshot only. Never copy Wi-Fi configuration or invoke a shell. */
static void fx_export_log(PilotUiOption *opt,void *unused)
{
    (void)unused;
    static char data[16385],check[16386];
    int (*open_file)(const char *,void **,int)=dlsym(RTLD_DEFAULT,"Fsys_Open");
    int (*seek_file)(void *,int64_t,int,int64_t *)=dlsym(RTLD_DEFAULT,"Fsys_Seek");
    int (*read_file)(void *,void *,size_t)=dlsym(RTLD_DEFAULT,"Fsys_Read");
    int (*close_file)(void *)=dlsym(RTLD_DEFAULT,"Fsys_Close");
    char path[96]; void *h=NULL; int64_t size=0;
    opt->action_text="Log unavailable";
    if(!open_file || !seek_file || !read_file || !close_file) return;
    ensure_pilot_drive_letter();
    snprintf(path,sizeof path,"%c:/pilot/log.txt",g_pilot_drive_letter);
    if(open_file(path,&h,1) || !h) return;
    int ok=!seek_file(h,0,SEEK_END,&size) && size>0;
    size_t len=size>16384 ? 16384 : ok ? (size_t)size : 0;
    if(ok) ok=!seek_file(h,size-(int64_t)len,SEEK_SET,NULL);
    for(size_t pos=0;ok && pos<len;) {
        int n=read_file(h,data+pos,len-pos);
        if(n<=0 || (size_t)n>len-pos) ok=0;
        else pos+=(size_t)n;
    }
    if(close_file(h) || !ok || memchr(data,0,len)) return;
    data[len]=0;
    snprintf(path,sizeof path,"%c:/pilot/log-tail.txt",g_pilot_drive_letter);
    opt->action_text=write_pilot_file_fsys(path,data,len) && read_pilot_file_fsys(path,check,sizeof check) &&
        !strcmp(data,check) ? "log-tail.txt" : "Export failed";
}
static PilotUiOption fx_export={.label="Export Logs",.kind=PILOT_UI_OPT_ACTION,
                                .action_text="Last 16 KiB",.on_change=fx_export_log};
