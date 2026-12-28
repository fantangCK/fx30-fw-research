/* Low priority: never replace Sony's visible guide or a Pilot toast. */
static char fx30_temp_text[32];
static uint64_t fx30_temp_until;
static uint64_t fx30_boot_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_BOOTTIME,&t)) return 0;
    return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;
}
__attribute__((visibility("default")))
int pilot_fx30_temp_text_v1(const char *text)
{
    uint64_t now=fx30_boot_ms();
    if (!g_lv_ui_available || !now) return 0;
    pthread_mutex_lock(&g_lv_lock);
    snprintf(fx30_temp_text,sizeof fx30_temp_text,"%s",text ? text : "");
    fx30_temp_until=text ? now+3500 : 0;
    pthread_mutex_unlock(&g_lv_lock);
    return 1;
}
static int fx30_temp_snapshot(char *text,size_t capacity)
{
    pthread_mutex_lock(&g_lv_lock);
    uint64_t now=fx30_temp_until ? fx30_boot_ms() : 0;
    int ready=now && now<fx30_temp_until;
    if (ready) snprintf(text,capacity,"%s",fx30_temp_text);
    else fx30_temp_until=0;
    pthread_mutex_unlock(&g_lv_lock);
    return ready;
}
