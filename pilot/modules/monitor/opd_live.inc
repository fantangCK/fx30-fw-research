/* Opt-in, bounded live sampling. Only the worker does recurring CP reads;
 * a validated native LCD pass must advance between two samples. Menu and
 * worker use the same delivery gate so no stale publish can follow Off. */
static pthread_mutex_t opd_delivery=PTHREAD_MUTEX_INITIALIZER;
static struct {
    uint64_t (*tick)(uint64_t);
    uint64_t epoch,last;
    unsigned frames,busy;
    int running;
} live;
static uint16_t opd_pixels[PILOT_OPD_PIXELS];

static void opd_live_stop(void)
{
    ++live.epoch;
    live.tick=NULL;
}
static void *opd_worker(void *unused)
{
    (void)unused;
    static MeterSample candidate;
    for(;;) {
        struct timespec delay={0,125000000};
        nanosleep(&delay,NULL);
        pthread_mutex_lock(&opd_delivery);
        if(!live.tick) {
            live.running=0;
            pthread_mutex_unlock(&opd_delivery);
            return NULL;
        }
        uint64_t epoch=live.epoch,tick=live.tick(opd_layer);
        if(!tick || tick==live.last) {
            pthread_mutex_unlock(&opd_delivery);
            continue;
        }
        if(tick==FX_CANVAS_RENEW) {
            const char *err=opd_present(NULL);
            if(!err) err=opd_acquire();
            if(err) {
                opd_live_stop();
                opd_log(err);
                (void)pilot_ui_show_text(err,2000);
                pthread_mutex_unlock(&opd_delivery);
                continue;
            }
            pthread_mutex_lock(&opd_lock);
            snapshot.valid=0;
            pthread_mutex_unlock(&opd_lock);
        }
        live.last=tick;
        pthread_mutex_unlock(&opd_delivery);

        /* No UI lock during DMA. Keep the old validated sample intact if
         * bank zero changes between reads, but never retry indefinitely. */
        const char *status=meter_capture_into(&candidate);
        pthread_mutex_lock(&opd_delivery);
        if(live.epoch!=epoch) {
            pthread_mutex_unlock(&opd_delivery);
            continue;
        }
        /* A host loss during the read invalidates this candidate. */
        uint64_t current=live.tick(opd_layer);
        if(current==FX_CANVAS_RENEW || (!current && tick!=FX_CANVAS_RENEW)) {
            live.last=0;
            pthread_mutex_unlock(&opd_delivery);
            continue;
        }
        if(tick!=FX_CANVAS_RENEW && !candidate.valid && !strcmp(status,"OPD busy; retry") && ++live.busy<4) {
            pthread_mutex_unlock(&opd_delivery);
            continue;
        }
        live.busy=0;
        pthread_mutex_lock(&opd_lock);
        snapshot=candidate;
        int draw=meter_render_locked(opd_pixels);
        pthread_mutex_unlock(&opd_lock);
        const char *error=draw ? opd_present(opd_pixels) : status;
        if(error) {
            if(!draw) (void)opd_present(NULL);
            opd_live_stop();
            opd_log(error);
            (void)pilot_ui_show_text(error,2000);
        } else if(++live.frames<=3 || !(live.frames%240)) {
            char msg[112];
            snprintf(msg,sizeof msg,"FX30_OPD_LIVE frame=%u tick=%llu %s",live.frames,
                     (unsigned long long)tick,status);
            opd_log(msg);
        }
        pthread_mutex_unlock(&opd_delivery);
    }
}
static int opd_live_start(void)
{
    live.tick=canvas->tick;
    if(!live.tick) return 0;
    live.last=0; /* blit clears old receipts before notifying the LCD */
    live.frames=live.busy=0;
    if(!live.running) {
        pthread_t worker;
        pthread_attr_t attr;
        if(pthread_attr_init(&attr)) goto fail;
        int failed=pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED) ||
                   pthread_create(&worker,&attr,opd_worker,NULL);
        pthread_attr_destroy(&attr);
        if(failed) goto fail;
        live.running=1;
    }
    return 1;
fail:
    opd_live_stop();
    opd_log("FX30_OPD_LIVE worker unavailable");
    return 0;
}
