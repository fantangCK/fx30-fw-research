/* Opt-in, read-only FX30 6.01 UPM GET. No CP work in the render hook. */
#include <time.h>
typedef int (*lv_temp_sink)(const char *);
static pthread_mutex_t lv_temp_lock=PTHREAD_MUTEX_INITIALIZER;
static int lv_temp_enabled,lv_temp_running;
static unsigned lv_temp_epoch;
static lv_temp_sink lv_temp_publish;

static int lv_temp_read(char text[32])
{
    int mc;
    text[0]=0;
    if (upm_temperature(2,&mc)!=1) return 0;
    snprintf(text,32,"CMOS %s%d.%d C",mc<0 ? "-" : "",abs(mc)/1000,abs(mc)%1000/100);
    return 1;
}

static void *lv_temp_worker(void *unused)
{
    (void)unused;
    unsigned epoch=0,delay=1;

    for (;;) {
        pthread_mutex_lock(&lv_temp_lock);
        if (!lv_temp_enabled) {
            lv_temp_running=0;
            pthread_mutex_unlock(&lv_temp_lock);
            return NULL;
        }
        if (epoch!=lv_temp_epoch) { epoch=lv_temp_epoch; delay=1; }
        pthread_mutex_unlock(&lv_temp_lock);

        char text[32]={0};
        int fresh=lv_temp_read(text);
        pthread_mutex_lock(&lv_temp_lock);
        if (lv_temp_enabled && epoch==lv_temp_epoch)
            lv_temp_publish(fresh ? text : NULL);
        pthread_mutex_unlock(&lv_temp_lock);
        delay=fresh ? 2 : delay<8 ? delay*2 : 8;
        for (unsigned i=0;i<delay*4;i++) {
            usleep(250000);
            pthread_mutex_lock(&lv_temp_lock);
            int changed=epoch!=lv_temp_epoch;
            pthread_mutex_unlock(&lv_temp_lock);
            if (changed) break;
        }
    }
}

static void lv_temp_toggle(PilotUiOption *opt,void *unused)
{
    (void)unused;
    pthread_mutex_lock(&lv_temp_lock);
    ++lv_temp_epoch;
    if (lv_temp_enabled) {
        lv_temp_enabled=0;
        lv_temp_publish(NULL);
        opt->action_text="OFF";
    } else {
        lv_temp_publish=(lv_temp_sink)dlsym(RTLD_DEFAULT,"pilot_fx30_temp_text_v1");
        if (!lv_temp_publish || !lv_temp_publish(NULL)) {
            opt->action_text="Unavailable";
        } else {
            pthread_t thread;
            if (!lv_temp_running && !pthread_create(&thread,NULL,lv_temp_worker,NULL)) {
                pthread_detach(thread);
                lv_temp_running=1;
            }
            lv_temp_enabled=lv_temp_running;
            opt->action_text=lv_temp_enabled ? "ON" : "Start failed";
        }
    }
    pthread_mutex_unlock(&lv_temp_lock);
}
