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
        static const char *const cn[]={"标准","4K OpenGate","5.7K OpenGate-测","1080P超采"};
        PilotUiOption video={.kind=PILOT_UI_OPT_ENUM,.label="Video Mode",.choices=modes,.choice_count=4};
        PilotOptionText v=fx30_option_text("pilot_videomodel.so",&video);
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
        assert(look.choices==choices && !strcmp(look.label,"Creative Look"));
    }
    puts("OK: bilingual FX30 submenu labels, choices and status switches");
}
