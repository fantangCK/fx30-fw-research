#include <assert.h>
#include <stdio.h>
#include "pilot_ui.h"
#include "localization.h"
static PilotMenuLang g_menu_lang;
#include "pilot_ui_option_language.inc"
#include "../../tools/menu_i18n.inc"
int main(void) {
    static const char *const choices[]={"Original","FL2/FL3","Fujifilm","Leica"};
    PilotUiOption look={.kind=PILOT_UI_OPT_ENUM,.label="Creative Look",.choices=choices,.choice_count=4};
    PilotUiOption os={.kind=PILOT_UI_OPT_ACTION,.label="1080P超采"};
    for (int i=0;i<4;i++) {
        int zh=i%2;
        g_menu_lang=zh?PILOT_LANG_ZH:PILOT_LANG_EN;
        static const char *const lcd_modes[]={"Off","Original","Adjusted","Split A/B"};
        PilotUiOption lcd={.label="Reference Chart",.kind=PILOT_UI_OPT_ENUM,.choices=lcd_modes,.choice_count=4};
        PilotOptionText chart=fx30_option_text("pilot_lcdcal.so",&lcd);
        PilotOptionText embedded=fx30_option_text("pilot_canvas.so",&lcd);
        assert(!strcmp(embedded.label,chart.label) && !strcmp(embedded.choices[3],chart.choices[3]));
        const char *owner=i<2?"pilot_canvas.so":"pilot_lcdcal.so";
        assert(!strcmp(fx30_menu_text(owner,"Last Scene Sample",zh),zh?"读取最近采样":"Last Scene Sample"));
        assert(!strcmp(fx30_menu_text(owner,"Photo 25",zh),zh?"单张回看 25":"Photo 25"));
        assert(!strcmp(fx30_menu_text(owner,"Check Movie View",zh),zh?"只读检查视频取景":"Check Movie View"));
        assert(!strcmp(fx30_menu_text(owner,"Check Single Photo",zh),zh?"只读检查单张回看":"Check Single Photo"));
        const char *const trial[]={"Cancel","Try for 3s"};
        PilotUiOption live={.label="Full LCD Red",.kind=PILOT_UI_OPT_ENUM,.choices=trial,.choice_count=2};
        PilotOptionText lab=fx30_option_text(owner,&live);
        assert(!strcmp(lab.label,zh?"整屏红增益试用":"Full LCD Red") && !strcmp(lab.choices[1],zh?"写入试用3秒":"Try for 3s"));
        assert(!strcmp(fx30_menu_text(owner,"Adjust Colors",zh),zh?"调节参数":"Adjust Colors"));
        assert(!strcmp(fx30_menu_text(owner,"Discard Changes",zh),zh?"撤销更改":"Discard Changes"));
        assert(!strcmp(fx30_menu_text(owner,"Try Changes",zh),zh?"临时试调":"Try Changes"));
        assert(!strcmp(chart.label,zh?"色卡预览":"Reference Chart") && !strcmp(chart.choices[3],zh?"左原右调":"Split A/B"));
        PilotUiOption more={.label="Preview Status",.kind=PILOT_UI_OPT_SUBMENU};
        assert(!strcmp(fx30_option_text(owner,&more).label,zh?"更多操作":"More Options"));
        PilotUiOption ref={.label="Reference Chart",.kind=PILOT_UI_OPT_SUBMENU};
        assert(!strcmp(fx30_option_text(owner,&ref).label,zh?"参考色卡":"Reference Chart"));
        assert(!strcmp(fx30_menu_text(owner,"Check LCD Source",zh),zh?"只读校色试算":"Check LCD Source"));
        assert(!strcmp(fx30_menu_text(owner,"Full Screen Chart",zh),zh?"全屏色卡":"Full Screen Chart"));
        assert(!strcmp(fx30_menu_text(owner,"Sprite drawn",zh),zh?"图层已绘制":"Sprite drawn"));
        assert(!strcmp(fx30_menu_text(owner,"Photo Calibration",zh),zh?"照片回看校色":"Photo Calibration"));
        assert(!strcmp(fx30_menu_text(owner,"Not supported",zh),zh?"暂不支持":"Not supported"));
        static const char *const colors[]={"White","Black","Gray","Red","Green","Blue"};
        PilotUiOption solid={.label="Solid Test",.kind=PILOT_UI_OPT_ENUM,.choices=colors,.choice_count=6};
        assert(!strcmp(fx30_option_text(owner,&solid).choices[1],zh?"黑色":"Black"));
        PilotUiOption temp={.label="Temperature",.kind=PILOT_UI_OPT_ENUM,.choice_count=15};
        PilotOptionText step=fx30_option_text(owner,&temp);
        assert(!strcmp(step.choices[0],zh?"-7 偏冷":"-7 Cool") && !strcmp(step.choices[9],zh?"+2 偏暖":"+2 Warm"));
        assert(!strcmp(step.choices[7],zh?"0 中性":"0 Neutral"));
        assert(!strcmp(fx30_menu_text("pilot_precapture.so","Photo state unknown",zh),zh?"拍照状态未知":"Photo state unknown"));
        assert(!strcmp(fx30_menu_text("pilot_precapture.so","Not still mode",zh),zh?"非照片模式":"Not still mode"));
        assert(!strcmp(fx30_menu_text("pilot_precapture.so","RAW drain pending",zh),
                       zh?"等待 RAW 缓存释放":"RAW drain pending"));
        assert(!strcmp(fx30_menu_text("pilot_precapture.so","Hi+ RAW+JPEG / No source",zh),
                       zh?"Hi+ RAW+JPEG 未接入预拍源":"Hi+ RAW+JPEG / No source"));
        static const char *const times[]={"1 s","2 s","3 s","5 s","0.1 s","0.2 s","0.3 s","0.5 s","0.8 s","5 frames","10 frames"};
        PilotUiOption pre={.kind=PILOT_UI_OPT_ENUM,.label="Pre-Capture Duration",.choices=times,.choice_count=11};
        assert(!strcmp(fx30_option_text("pilot_precapture.so",&pre).choices[10],zh?"10 张":"10 frames"));
        static const char *const usb_en[]={"USB SSD Record","USB SSD Slot","USB SSD Eject","USB SSD Bus"};
        static const char *const usb_zh[]={"SSD 外录开关","SSD 槽位","弹出 SSD","USB 总线枚举"};
        for(size_t j=0;j<sizeof usb_en/sizeof *usb_en;j++) {
            PilotUiOption usb={.kind=PILOT_UI_OPT_ACTION,.label=usb_en[j],.action_text="OFF: No SSD daemon"};
            assert(!strcmp(fx30_option_text("pilot_usbssd.so",&usb).label,zh?usb_zh[j]:usb_en[j]));
            assert(usb.label==usb_en[j] && !strcmp(usb.action_text,"OFF: No SSD daemon"));
        }
        assert(!strcmp(fx30_menu_text("pilot_usbssd.so","OFF: No SSD daemon",zh),
                       zh?"OFF: 无 SSD 服务":"OFF: No SSD daemon"));
        assert(!strcmp(fx30_menu_text("pilot_usbssd.so","ON: Slot 2",zh),zh?"ON: 槽位 2":"ON: Slot 2"));
        assert(!strcmp(fx30_menu_text("pilot_usbssd.so","Ejected",zh),zh?"已弹出":"Ejected"));
        assert(!strcmp(fx30_menu_text("pilot_usbssd.so","Blocked: No host role",zh),
                       zh?"未开启 USB 主机模式":"Blocked: No host role"));
        static const char *const guides[]={"None","Thirds","Golden"};
        PilotUiOption grid={.kind=PILOT_UI_OPT_ENUM,.label="Guides",.choices=guides,.choice_count=3};
        assert(!strcmp(fx30_option_text("pilot_grid.so",&grid).choices[2],zh?"黄金分割":"Golden"));
        grid.label="Profile";
        assert(!strcmp(fx30_option_text("pilot_grid.so",&grid).choices[2],"Golden"));
        static const char *const wifi[]={"默认","强制使用 wifi.conf","仅使用系统 Wi-Fi"};
        PilotUiOption sdb={.kind=PILOT_UI_OPT_ENUM,.label="WiFi 配置",.choices=wifi,.choice_count=3};
        assert(!strcmp(fx30_menu_text("pilot_checks.so","Live View Temperature",zh),
                       zh?"实时取景温度":"Live View Temperature"));
        static const char *const scopes[]={"Off","Luma","RGB Parade","RGB Wave","RGB Hist"};
        PilotUiOption meter={.kind=PILOT_UI_OPT_ENUM,.label="OPD Scope",.choices=scopes,.choice_count=5};
        PilotOptionText scope=fx30_option_text("pilot_monitor.so",&meter);
        assert(!strcmp(scope.choices[3],zh?"RGB 叠加波形":"RGB Wave"));
        assert(!strcmp(fx30_menu_text("pilot_monitor.so","No OPD source",zh),zh?"无 OPD 数据源":"No OPD source"));
        PilotOptionText w=fx30_option_text("pilot_sdb.so",&sdb);
        assert(!strcmp(w.label,zh?"WiFi 配置":"WiFi Configuration"));
        assert(!strcmp(w.choices[2],zh?"仅使用系统 Wi-Fi":"System Wi-Fi only"));
        assert(!strcmp(fx30_menu_text("pilot_sdb.so","无线调试",zh),zh?"无线调试":"Wireless Debug"));
        assert(!strcmp(fx30_menu_text("pilot_sdb.so","Remote Shell",zh),zh?"远程 Shell":"Remote Shell"));
        assert(!strcmp(fx30_menu_text("pilot_sdb.so","立即重启",zh),zh?"立即重启":"Restart now"));
        assert(sdb.choices==wifi && !strcmp(sdb.label,"WiFi 配置"));
        static const char *const modes[]={"Standard","4K Open Gate","5.7K Open Gate (Test)","HD Oversampling"};
        static const char *const cn[]={"标准","4K OpenGate","5.7K OpenGate","1080P超采"};
        PilotUiOption video={.kind=PILOT_UI_OPT_ENUM,.label="Video Mode",.choices=modes,.choice_count=4};
        PilotOptionText v=fx30_option_text("pilot_videomodel.so",&video);
        assert(!strcmp(fx30_menu_text("pilot_videomodel.so",modes[2],zh),zh?cn[2]:modes[2]));
        assert(!strcmp(v.label,zh?"模式切换":"Video Mode"));
        for(int j=0;j<4;j++) assert(!strcmp(v.choices[j],zh?cn[j]:modes[j]));
        PilotOptionText t=fx30_option_text("pilot_looks.so",&look);
        assert(!strcmp(t.label,zh?"创意外观":"Creative Look"));
        assert(!strcmp(t.choices[2],zh?"富士":"Fujifilm"));
        assert(!strcmp(fx30_option_text("pilot_videomodel.so",&os).label,zh?"1080P超采":"HD Oversampling"));
        assert(!strcmp(fx30_menu_text("pilot_checks.so","Check",zh),zh?"检查":"Check"));
        assert(!strcmp(fx30_menu_text("pilot_playback.so","Playback blocked",zh),zh?"回放已禁用":"Playback blocked"));
        assert(!strcmp(fx30_menu_text("other.so","Check",zh),"Check"));
        assert(!strcmp(fx30_menu_text("pilot_checks.so","42 C",zh),"42 C"));
        assert(!strcmp(fx30_menu_text("pilot_checks.so","UPM Box Temperature",zh),zh?"机身温度":"UPM Box Temperature"));
        assert(!strcmp(fx30_menu_text("pilot_checks.so","Not initialized",zh),zh?"尚未初始化":"Not initialized"));
        assert(look.choices==choices && !strcmp(look.label,"Creative Look"));
    }
    puts("OK: bilingual FX30 submenu labels, choices and status switches");
}
