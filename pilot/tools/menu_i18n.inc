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
    if (!strcmp(module,"pilot_lcdcal.so") || !strcmp(module,"pilot_canvas.so")) {
        static const struct { const char *en,*cn; } lcd[]={
            {"Live View Calibration","实时取景校色"},{"Photo Calibration","照片回看校色"},
            {"Last Scene Sample","读取最近采样"},{"No sample","无有效采样"},{"Menu sample","菜单内采样"},
            {"Still 00","照片取景 00"},{"Movie 00","视频取景 00"},{"Photo 20","单张回看 20"},
            {"Photo 23","单张回看 23"},{"Photo 25","单张回看 25"},
            {"Check Movie View","只读检查视频取景"},{"Check Single Photo","只读检查单张回看"},
            {"Probe Status","最近检查状态"},{"Stop Probe","停止检查"},{"Movie LV seen","已检测视频取景"},
            {"Single photo seen","已检测单张回看"},{"Exit to movie LV","请退出至视频取景"},
            {"Open one photo","请打开单张回看"},{"Top layer mismatch","前台画面已变化"},
            {"Check Still View","只读检查照片取景"},{"Full LCD Red","整屏红增益试用"},
            {"Trial Status","取景试用状态"},{"Stop Trial","停止取景试用"},{"Source Simulation","源表试算"},
            {"Exit to still LV","请退出至照片取景"},{"Still LV seen","已检测照片取景"},
            {"View not seen","未检测到目标画面"},{"Refresh sent","已请求刷新"},{"Stock requested","已请求恢复原色"},
            {"Trial stopped","试用已停止"},{"Locked: check LCD","已锁止，检查后屏"},
            {"Need LCD base","缺本机基线"},{"Lab unavailable","缺实验接口"},{"Red only: 1-6","仅红色正负1至6"},
            {"Check LV first","请先检查照片取景"},{"Save first","请先保存预设"},{"Stop","停止"},
            {"3s lab","3秒试用"},{"Full Screen Chart","全屏色卡"},{"Check LCD Source","只读校色试算"},
            {"Matrix 0 (Q9)","矩阵首项 (Q9)"},{"Curve 0 [24]","首路曲线中点"},
            {"Simulated Changes","试算变化项"},{"Read only","只读试算"},
            {"Simulated only","仅试算未应用"},{"No reader","无读取接口"},
            {"Source rejected","源表未通过"},{"Check STBY/LCD","检查待机与内屏"},
            {"Sprite drawn","图层已绘制"},
            {"Full LCD","整屏校色"},{"Adjustment Scope","调节范围"},{"Not supported","暂不支持"},
            {"More Options","更多操作"},{"Show Chart","显示色卡"},{"Chart Type","色卡类型"},
            {"Display Mode","显示方式"},{"Grayscale Test","灰阶测试"},{"RGB Test","RGB 测试"},
            {"Solid Test","纯色测试"},{"Show","显示"},{"Copy Profile","复制预设"},
            {"Restore Defaults","恢复默认预设"},{"Calibration Status","校色状态"},
            {"Finish trial","请先结束试调"},{"Same profile","已是当前预设"},{"Unsaved target","目标组未保存"},
            {"Draft A","已复制到 A 草稿"},{"Draft B","已复制到 B 草稿"},{"Draft C","已复制到 C 草稿"},
            {"Draft reset","草稿已重置"},
            {"Adjust Colors","调节参数"},{"Discard Changes","撤销更改"},{"Try Changes","临时试调"},
            {"Before trial","恢复试调前"},{"Last saved","恢复已存值"},
            {"Edit Chart","开始色卡编辑"},{"Compare Original","切换原色对比"},{"Cancel Edit","取消本次编辑"},
            {"Start","开始"},{"Editing","编辑中"},{"Start first","请先开始编辑"},{"Cancel","取消"},
            {"Off","关闭"},{"Original","原始色卡"},{"Adjusted","调整后"},
            {"Profile","校色预设"},{"Reference Chart","色卡预览"},{"Color and Tone","色彩与影调"},
            {"RGB Balance","RGB 平衡"},{"Profile Actions","预设管理"},{"Preview Status","预览状态"},
            {"Temperature","色温"},{"Tint","色调"},{"Saturation","饱和度"},{"Contrast","对比度"},
            {"Red","红色"},{"Green","绿色"},{"Blue","蓝色"},{"Chart only","仅预览色卡"},
            {"Save Profile","保存预设"},{"Undo Changes","撤销未保存调整"},
            {"Reset Tuning","全部归零"},{"Reload Profile","从卡重读"},
            {"Save","保存"},{"Undo","撤销"},{"Zero","归零"},{"Reload","读取"},
            {"SD only","已存卡，未应用"},{"Saved","已保存"},{"Save failed","保存失败"},{"Loaded","已读取"},{"Read failed","读取失败"},
            {"Invalid profile","预设无效"},{"Edited","未保存"},{"No Canvas","画布不可用"},
            {"Canvas busy","画布占用中"},{"Chart failed","色卡绘制失败"},
            {"Invalid tuning","参数无效"},{"Chart queued","色卡已提交"}
        };
        for(size_t i=0;i<sizeof lcd/sizeof *lcd;i++)
            if(option_text_matches(value,lcd[i].en,lcd[i].cn)) return zh?lcd[i].cn:lcd[i].en;
        return value;
    }
    if (!strcmp(module,"pilot_precapture.so")) {
        static const struct { const char *en,*cn; } photo[]={
            {"Photo state unknown","拍照状态未知"},{"Recording","正在录像"},
            {"RAW drain pending","等待 RAW 缓存释放"},
            {"Hi+ RAW+JPEG / No source","Hi+ RAW+JPEG 未接入预拍源"},
            {"Not still mode","非照片模式"},{"Capture blocked","当前不可拍照"}
        };
        for(size_t i=0;i<sizeof photo/sizeof *photo;i++)
            if(option_text_matches(value,photo[i].en,photo[i].cn)) return zh?photo[i].cn:photo[i].en;
    }
    if (!strcmp(module,"pilot_menu_layout.so")) {
        static const struct { const char *en,*cn; } layout[]={
            {"Reload Layout","重载菜单布局"},{"Default Layout","临时恢复默认布局"},
            {"This session","仅本次"},{"JSON loaded","布局已加载"},{"Default","默认布局"},
            {"Read failed","读取失败"},{"Invalid layout","布局无效"}
        };
        for(size_t i=0;i<sizeof layout/sizeof *layout;i++)
            if(option_text_matches(value,layout[i].en,layout[i].cn)) return zh?layout[i].cn:layout[i].en;
        return value;
    }
    if (!strcmp(module,"pilot_grid.so")) {
        static const struct { const char *en, *cn; } grid[] = {
            {"Composition","构图辅助"}, {"Profile","预设"}, {"Guides","参考线"},{"Saved guide","原预设参考线"},
            {"Reference Area","显示范围"}, {"Auto image","自动取景"},
            {"LCD 16:9","屏幕 16:9"}, {"LCD 3:2","屏幕 3:2"}, {"LCD 4:3","屏幕 4:3"},
            {"Framing","画幅与遮幅"}, {"Line Style","线条样式"}, {"Presets and Tuning","预设与微调"},
            {"Frame","主画幅"}, {"Second Frame","辅助画幅"},
            {"Profile Status","预设状态"}, {"Current Value","当前数值"}, {"Adjust","调整数值"},
            {"Edited","尚未保存"}, {"Paused","暂停显示"}, {"Image queued","已提交取景叠加"},
            {"Select guide or frame","请选择参考线或画幅"},
            {"Matte","遮幅"}, {"Opacity","不透明度"},
            {"Line Color","线色"}, {"Dashed","虚线"}, {"Rotate Ratio","旋转比例"},
            {"Parameter","微调项目"}, {"Edit Profile","保存或重置"}, {"Grid Status","显示状态"},
            {"No image viewport","未确认图像视口"}, {"Canvas unavailable","画布不可用"}, {"Canvas busy","画布已占用"},
            {"Canvas limit","画布超限"}, {"Invalid ratio","比例无效"}, {"Save A/B/C","保存当前组"},
            {"Reset current","恢复默认"}, {"Decrease","减小"}, {"Increase","增大"},
            {"Width","线宽"}, {"Columns","列数"}, {"Rows","行数"},
            {"X offset","水平偏移"}, {"Y offset","垂直偏移"}, {"Aspect W","比例宽"},
            {"Aspect H","比例高"}, {"Thirds","三分"}, {"Golden","黄金分割"},
            {"Thirds + X","三分加对角"}, {"Horizontal","水平"}, {"Vertical","垂直"},
            {"Cross","十字"}, {"Rows / cols","自定义行列"}, {"Spiral TL","左上螺旋"},
            {"Spiral TR","右上螺旋"}, {"Spiral BL","左下螺旋"}, {"Spiral BR","右下螺旋"},
            {"Symmetry","对称线"}, {"White","白"}, {"Yellow","黄"},
            {"Cyan","青"}, {"Red","红"}, {"Black","黑"},
            {"None","无"}, {"Custom","自定义"}, {"Saved","已保存"},
            {"Save failed","保存失败"},
            {"Off","关闭"}, {"Cancel","取消"}, {"Ready","已就绪"}
        };
        for(size_t i=0;i<sizeof grid/sizeof grid[0];i++)
            if(option_text_matches(value,grid[i].en,grid[i].cn)) return zh?grid[i].cn:grid[i].en;
        return value;
    }
    if (!strcmp(module,"pilot_usbssd.so")) {
        /* Keep the explicit switch state visible; localize only the menu copy. */
        if (!strcmp(value,"OFF") || !strcmp(value,"ON")) return value;
        static const struct { const char *en,*cn; } ssd[]={
            {"OFF: No SSD daemon","OFF: 无 SSD 服务"}, {"OFF: Check SSD","OFF: 请检查 SSD"},
            {"ON: Slot 1","ON: 槽位 1"}, {"ON: Slot 2","ON: 槽位 2"},
            {"Check slot","检查槽位"}, {"Slot 1","槽位 1"}, {"Slot 2","槽位 2"},
            {"Eject","弹出"}, {"Ejecting","正在弹出"}, {"Ejected","已弹出"},
            {"Waiting for SSD","等待 SSD"}, {"Linking SSD","正在连接 SSD"},
            {"Checking exFAT","正在检查 exFAT"}, {"Suspended","已挂起"},
            {"Turn SSD off first","请先关闭 SSD 外录"}, {"Not confirmed","未确认"},
            {"Check SSD daemon","请检查 SSD 服务"}, {"Check SSD state","请检查 SSD 状态"},
            {"Check USB recovery","请检查 USB 恢复状态"}, {"State unknown","状态未知"},
            {"Request rejected","请求被拒绝"}
        };
        for(size_t i=0;i<sizeof ssd/sizeof *ssd;i++)
            if(option_text_matches(value,ssd[i].en,ssd[i].cn)) return zh?ssd[i].cn:ssd[i].en;
    }
    if ((strcmp(module,"pilot_monitor.so") && strcmp(module,"pilot_precapture.so") &&
        strcmp(module,"pilot_usbssd.so") && strcmp(module,"pilot_fan.so") && strcmp(module,"pilot_checks.so") &&
        strcmp(module,"pilot_looks.so") && strcmp(module,"pilot_videomodel.so") &&
        strcmp(module,"pilot_playback.so"))) return value;
    static const struct { const char *en, *cn; } entries[] = {
        {"OPD Scope","测光示波器"}, {"OPD Curve","测光曲线"}, {"OPD Source","OPD 数据源"},
        {"No OPD source","无 OPD 数据源"}, {"Waiting for OPD","等待 OPD 数据"}, {"OPD received","已收到 OPD 数据"},
        {"No still source / writer","未接入照片源或写入端"}, {"Blocked","未开放"},
        {"Blocked: Target unverified","未验证录制目标"}, {"Blocked: Host off","未开启主机模式"},
        {"Blocked: No USB disk","未见 USB 硬盘"}, {"Blocked: Gadget","USB 从设备模式"},
        {"Blocked: Read-only","硬盘只读"}, {"Blocked: No direct mount","硬盘未直接挂载"},
        {"Blocked: No host role","未开启 USB 主机模式"}, {"Blocked: VBUS low","VBUS 低电平"},
        {"USB SSD Photo","照片外存"}, {"No photo source","未接入原片"},
        {"Photo copy off","未开启"}, {"Photo copy on","已开启"},
        {"Reconnect SSD","请重新连接 SSD"}, {"Check SSD files","请检查 SSD 文件"},
        {"USB SSD Record","SSD 外录开关"}, {"USB SSD Status","USB 角色与磁盘"},
        {"USB SSD Disk","SSD 设备信息"}, {"USB SSD Transport","SSD 传输链路"},
        {"USB SSD Slot","SSD 槽位"}, {"USB SSD Eject","弹出 SSD"},
        {"USB SSD VBUS","USB 供电状态"}, {"USB SSD Bus","USB 总线枚举"},
        {"USB SSD Preflight","外录预检"},
        {"USB Host Status","USB 主机状态"}, {"USB Disk Status","USB 硬盘状态"},
        {"USB device mode","USB 从设备模式"}, {"No role active","未激活 USB 角色"},
        {"Host, no hub","主机未枚举"},
        {"Root hub active","根集线器已枚举"}, {"No root hub","未见根集线器"},
        {"No USB disk","未见 USB 硬盘"}, {"Disk found","已识别硬盘"},
        {"Mounted RO","已只读挂载"}, {"Mounted RW","已读写挂载"},
        {"Multiple disks/mounts","多个磁盘或挂载点"}, {"Disk probe failed","硬盘检测失败"},
        {"MSC, no block","存储接口已识别，未见盘"}, {"No capacity","未读到容量"},
        {"Still Fan","静态拍摄风扇"},
        {"Fan Policy","风扇策略"}, {"Read Fan Policy","读取风扇策略"},
        {"Sony Fan Policy","原厂风扇策略"},
        {"Auto","自动"}, {"Minimum","最低"}, {"Off in Rec","录制时关闭"}, {"Always Off","始终关闭"},
        {"Standard","标准模式"}, {"4K Open Gate","4K OpenGate"},
        {"5.7K Open Gate (Test)","5.7K OpenGate"},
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
        {"Live View Temperature","实时取景温度"}, {"UPM Box Temperature","机身温度"},
        {"Not initialized","尚未初始化"}, {"Invalid reading","读数无效"},
        {"Box read error","机身读取失败"},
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
    if(module && opt && opt->label && (!strcmp(module,"pilot_lcdcal.so") || !strcmp(module,"pilot_canvas.so"))) {
        if(zh && opt->kind==PILOT_UI_OPT_SUBMENU && !strcmp(opt->label,"Reference Chart"))
            text.label="参考色卡";
        if(zh && opt->kind==PILOT_UI_OPT_ENUM) {
            static const struct { const char *label; size_t n; const char *choices[6]; } lists[]={
                {"Full LCD Red",2,{"取消","写入试用3秒"}},
                {"Chart Type",4,{"24 色卡","16 级灰阶","RGB 色条","纯色"}},
                {"Display Mode",3,{"原始色卡","调整后","左原右调"}},
                {"Solid Test",6,{"白色","黑色","灰色","红色","绿色","蓝色"}},
                {"Copy Profile",4,{"取消","复制到 A","复制到 B","复制到 C"}},
                {"Reload Profile",2,{"取消","放弃更改并重读"}},
                {"Restore Defaults",2,{"取消","重置当前草稿"}}
            };
            for(size_t i=0;i<sizeof lists/sizeof *lists;i++)
                if(opt->choice_count==lists[i].n && !strcmp(opt->label,lists[i].label)) text.choices=lists[i].choices;
        }
        if(opt->kind==PILOT_UI_OPT_SUBMENU && !strcmp(opt->label,"Preview Status"))
            text.label=zh?"更多操作":"More Options";
        if(zh && opt->kind==PILOT_UI_OPT_ENUM && opt->choice_count==4 && !strcmp(opt->label,"Reference Chart")) {
            static const char *const modes[]={"关闭","原始色卡","调整后","左原右调"};
            text.choices=modes;
        }
        if(opt->kind==PILOT_UI_OPT_ENUM && opt->choice_count==15) {
            /* Stable pointers: the native picker keeps these after this call. */
#define LCD_STEPS(lo,zero,hi) {"-7 " lo,"-6 " lo,"-5 " lo,"-4 " lo,"-3 " lo,"-2 " lo,"-1 " lo,"0 " zero, \
                               "+1 " hi,"+2 " hi,"+3 " hi,"+4 " hi,"+5 " hi,"+6 " hi,"+7 " hi}
            static const char *const temperature[][15]={LCD_STEPS("Cool","Neutral","Warm"),LCD_STEPS("偏冷","中性","偏暖")};
            static const char *const tint[][15]={LCD_STEPS("Green","Neutral","Magenta"),LCD_STEPS("偏绿","中性","偏品红")};
#undef LCD_STEPS
            if(!strcmp(opt->label,"Temperature")) text.choices=temperature[zh];
            if(!strcmp(opt->label,"Tint")) text.choices=tint[zh];
        }
    }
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
        static const char *const cn[]={"标准","4K OpenGate","5.7K OpenGate","1080P超采"};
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
        if (!strcmp(module,"pilot_grid.so") && opt->label && opt->choices && opt->choice_count<=13) {
            /* Stable picker storage per row. Never translate user preset names. */
            static const char *const fields[]={"Guides","Frame","Second Frame","Matte",
                "Opacity","Line Color","Parameter","Edit Profile","Reference Area","Adjust"};
            static const char *choices[sizeof fields/sizeof fields[0]][13];
            for(size_t i=0;i<sizeof fields/sizeof fields[0];i++) if(!strcmp(opt->label,fields[i])) {
                for(size_t j=0;j<opt->choice_count;j++) choices[i][j]=fx30_menu_text(module,opt->choices[j],1);
                text.choices=choices[i];
                break;
            }
        }
        static const char *const duration[]={"1 秒","2 秒","3 秒","5 秒","0.1 秒","0.2 秒","0.3 秒","0.5 秒","0.8 秒","5 张","10 张"};
        static const char *const meter[]={"关闭","亮度波形","RGB 分量波形","RGB 叠加波形","RGB 直方图"};
        if (!strcmp(module,"pilot_monitor.so") && opt->label && opt->choice_count==5) {
            if (!strcmp(opt->label,"OPD Scope")) text.choices=meter;
        }
        if (!strcmp(module,"pilot_precapture.so") && opt->label && !strcmp(opt->label,"Pre-Capture Duration") && (opt->choice_count==4 || opt->choice_count==11)) text.choices=duration;
    }
    return text;
}
