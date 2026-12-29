/* Render-time translations for the FX30 menu host. Never change registered options. */
static const char *fx30_menu_text(const char *module, const char *value, int zh)
{
    if (!module || !value) return value;
    if (!strcmp(module,"pilot_sdb.so")) {
        static const struct { const char *en, *cn; } sdb[] = {
            {"Wireless Debug","无线调试"}, {"Remote Shell","远程 Shell"},
            {"Debug Exec","调试模块执行"}, {"Remote Reboot","远程重启"},
            {"WiFi Configuration","WiFi 配置"}, {"Restart Camera","重启相机"},
            {"Restart now","立即重启"}
        };
        for (size_t i=0;i<sizeof sdb/sizeof sdb[0];++i)
            if (option_text_matches(value,sdb[i].en,sdb[i].cn))
                return zh ? sdb[i].cn : sdb[i].en;
        return value;
    }
    if ((strcmp(module,"pilot_monitor.so") && strcmp(module,"pilot_precapture.so") &&
        strcmp(module,"pilot_usbssd.so") && strcmp(module,"pilot_usb_storage.so") && strcmp(module,"pilot_fan.so") && strcmp(module,"pilot_checks.so") &&
        strcmp(module,"pilot_looks.so") && strcmp(module,"pilot_videomodel.so") &&
        strcmp(module,"pilot_playback.so"))) return value;
    static const struct { const char *en, *cn; } entries[] = {
        {"OPD Scope","测光示波器"}, {"OPD Curve","测光曲线"}, {"OPD Source","OPD 数据源"},
        {"No OPD source","无 OPD 数据源"}, {"Waiting for OPD","等待 OPD 数据"}, {"OPD received","已收到 OPD 数据"},
        {"No still source / writer","未接入照片源或写入端"}, {"Blocked","未开放"},
        {"Blocked: Target unverified","未验证录制目标"}, {"Blocked: Host off","未开启主机模式"},
        {"Blocked: No USB disk","未见 USB 硬盘"}, {"Blocked: Gadget","USB 从设备模式"},
        {"Blocked: Read-only","硬盘只读"}, {"Blocked: No direct mount","硬盘未直接挂载"},
        {"USB Host Status","USB 主机状态"}, {"USB Disk Status","USB 硬盘状态"},
        {"USB device mode","USB 从设备模式"}, {"No role active","未激活 USB 角色"},
        {"Host, no hub","主机未枚举"},
        {"Root hub active","根集线器已枚举"}, {"No root hub","未见根集线器"},
        {"No USB disk","未见 USB 硬盘"}, {"Disk found","已识别硬盘"},
        {"Mounted RO","已只读挂载"}, {"Mounted RW","已读写挂载"},
        {"Multiple mounts","多个挂载点"}, {"Probe failed","检测失败"},
        {"Still Fan","静态拍摄风扇"},
        {"Fan Policy","风扇策略"}, {"Read Fan Policy","读取风扇策略"},
        {"Sony Fan Policy","原厂风扇策略"},
        {"Auto","自动"}, {"Minimum","最低"}, {"Off in Rec","录制时关闭"}, {"Always Off","始终关闭"},
        {"Standard","标准模式"}, {"4K Open Gate","4K OpenGate"},
        {"5.7K Open Gate (Test)","5.7K OpenGate-测"},
        {"HD Oversampling","1080P超采"}, {"Video Mode","模式切换"}, {"Open Gate","全域读出"},
        {"3:2 Playback","3:2回放"},
        {"Playback Status","回放状态"}, {"Playback blocked","回放已禁用"},
        {"Cold boot required","需冷启动"}, {"Decoder only","仅解码器"},
        {"Creative Look","创意外观"}, {"Check Look State","检查外观状态"},
        {"Restore Original Look","恢复原厂外观"}, {"Original","原始外观"},
        {"Fujifilm","富士"}, {"Leica","徕卡"}, {"Original restored","已恢复原厂"},
        {"CP unknown","CP 状态未知"}, {"Restart Required","需要重启"},
        {"Look Failed","外观设置失败"}, {"Look Applied","外观已应用"},
        {"CL transaction failed","外观事务失败"}, {"CL verify failed","外观校验失败"},
        {"CL index read failed","索引读取失败"}, {"Verified","已验证"},
        {"Wi-Fi Log Start / Stop","启动或停止 Wi-Fi 日志"},
        {"Wi-Fi Log Status","Wi-Fi 日志状态"}, {"LCD Calibration Table","液晶屏校色表"},
        {"Next Thermal Zone","下一温区"}, {"Sampled Peak","采样峰值"},
        {"Live View Temperature","实时取景温度"},
        {"SDB Diagnostics","SDB 诊断"}, {"Temperature (Highest Zone)","最高温区温度"},
        {"RAW Menu Slot","RAW 菜单槽位"}, {"ADC14 Selector Status","ADC14 选择器状态"},
        {"CP UIPC Bridge","CP UIPC 通信状态"}, {"Check","检查"}, {"Read","读取"},
        {"Restore","恢复"}, {"Log report","记录报告"}, {"10 min","10 分钟"},
        {"ON","开"}, {"OFF","关"}, {"Off","已关闭"}, {"Busy","忙碌"}, {"Check again","再按查看"},
        {"Unknown","未知"}, {"Unavailable","不可用"}, {"Restore required","需要恢复"},
        {"Recovery required","需手动恢复"}, {"Starting","正在启动"}, {"Stopping","正在停止"},
        {"Sending","正在发送"}, {"Start failed","启动失败"}, {"Pair first","请先配对"},
        {"Pairing error","配对失败"}, {"No connection","连接失败"}, {"TLS rejected","TLS 验证失败"},
        {"PC rejected","电脑拒绝连接"}, {"No Fsys","文件系统不可用"},
        {"No Fsys API","缺文件接口"}, {"Log failed","记录失败"}, {"Logged","已记录"},
        {"Missing files","缺少文件"}, {"No CP image","无 CP 镜像"}, {"Table found","已找到校色表"},
        {"Mismatch","不匹配"}, {"387 enabled","387 已启用"}, {"387 incomplete","387 未完整启用"},
        {"387 blocked","387 已阻止"}, {"387 supported","387 已支持"}, {"Query unknown","结果未知"},
        {"Stock","原厂"}, {"Stock: A000 I/O error","原厂:A000 I/O错误"},
        {"Burst: Stock","连拍：原厂"}, {"Burst: A000!","连拍：A000!"},
        {"Other drive: Stock","其他驱动：原厂"}, {"Other drive: A000!","其他驱动：A000!"},
        {"Drive: Stock","驱动：原厂"}, {"Drive: A000!","驱动：A000!"},
        {"Mixed / foreign","混合或未知"}, {"CP unavailable","CP 不可用"},
        {"RAW unavailable","RAW 不可用"}, {"Not active","未启用"},
        {"A000, want Stock","A000，目标原厂"}, {"Stock, want A000","原厂，目标A000"},
        {"Ready","已就绪"}, {"RAM ready","内存已就绪"}, {"Hook only!","仅有挂钩！"},
        {"Handler inactive","处理器未启用"}, {"RAM stock/file ready","内存原厂/已就绪"},
        {"Not installed","未安装"}, {"Foreign/mixed","未知或混合"},
        {"CP RAM read failed","CP 内存读取失败"}, {"RAM stock","原厂内存"},
        {"Unexpected state","状态异常"}
    };
    if (!strcmp(value,"Oversampling")) value="HD Oversampling";
    for (size_t i=0;i<sizeof entries/sizeof entries[0];++i)
        if (!strcmp(value,entries[i].en) || !strcmp(value,entries[i].cn))
            return zh ? entries[i].cn : entries[i].en;
    return value;
}

static PilotOptionText fx30_option_text(const char *module, const PilotUiOption *opt)
{
    PilotOptionText text=pilot_option_text(module,opt);
    int zh=g_menu_lang==PILOT_LANG_ZH;
    text.label=fx30_menu_text(module,text.label,zh);
    if(zh && opt && opt->label && module && !strcmp(module,"pilot_menu_ui.so")) {
        static const char *const reset[]={"取消","仅重置界面"};
        if(!strcmp(opt->label,"Reset Settings")) { text.label="重置设置"; text.choices=reset; }
        if(!strcmp(opt->label,"Startup Notification")) text.label="启动通知";
        if(!strcmp(opt->label,"OSD Notification")) text.label="屏幕通知";
    }
    if (module && !strcmp(module,"pilot_sdb.so") && opt && opt->kind==PILOT_UI_OPT_ENUM &&
        option_text_matches(opt->label,"WiFi Configuration","WiFi 配置")) {
        static const char *const en[]={"Default","Force wifi.conf","System Wi-Fi only"};
        static const char *const cn[]={"默认","强制使用 wifi.conf","仅使用系统 Wi-Fi"};
        const char *const *choices=option_localized_choices(opt,en,cn,3,g_menu_lang);
        if (choices) text.choices=choices;
    }
    if (module && !strcmp(module,"pilot_videomodel.so") && opt && opt->kind==PILOT_UI_OPT_ENUM &&
        option_text_matches(opt->label,"Video Mode","视频模式")) {
        static const char *const en[]={"Standard","4K Open Gate","5.7K Open Gate (Test)","HD Oversampling"};
        static const char *const cn[]={"标准","4K OpenGate","5.7K OpenGate-测","1080P超采"};
        const char *const *choices=option_localized_choices(opt,en,cn,4,g_menu_lang);
        if (choices) text.choices=choices;
    }
    if (module && !strcmp(module,"pilot_looks.so") && opt && opt->kind==PILOT_UI_OPT_ENUM) {
        static const char *const en[]={"Original","FL2/FL3","Fujifilm","Leica"};
        static const char *const cn[]={"原始外观","FL2/FL3","富士","徕卡"};
        const char *const *choices=option_localized_choices(opt,en,cn,4,g_menu_lang);
        if (choices) text.choices=choices;
    }
    if (module && opt && opt->kind==PILOT_UI_OPT_ENUM && g_menu_lang==PILOT_LANG_ZH) {
        static const char *const duration[]={"1 秒","2 秒","3 秒","5 秒"};
        static const char *const meter[]={"关闭","亮度波形","RGB 分量波形","RGB 叠加波形","RGB 直方图"};
        if (!strcmp(module,"pilot_monitor.so") && opt->label && opt->choice_count==5) {
            if (!strcmp(opt->label,"OPD Scope")) text.choices=meter;
        }
        if (!strcmp(module,"pilot_precapture.so") && opt->label && !strcmp(opt->label,"Pre-Capture Duration") && opt->choice_count==4) text.choices=duration;
    }
    return text;
}
