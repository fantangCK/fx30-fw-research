static pthread_mutex_t opd_lock=PTHREAD_MUTEX_INITIALIZER;
static struct {
    int bound,mode,curve;
    unsigned cols,rows;
    uint32_t sequence;
} opd;

int pilot_monitor_bind_opd_v1(int available)
{
    pthread_mutex_lock(&opd_lock);
    memset(&opd,0,sizeof opd);
    opd.bound=available==1;
    options[OPD_SCOPE].value=options[OPD_CURVE].value=0;
    options[OPD_SOURCE].action_text="Read";
    pthread_mutex_unlock(&opd_lock);
    return available==1;
}

int pilot_monitor_opd_source_v1(void)
{
    pthread_mutex_lock(&opd_lock);
    int received=opd.sequence!=0;
    pthread_mutex_unlock(&opd_lock);
    return received;
}

static void opd_change(PilotUiOption *o,void *unused)
{
    (void)unused;
    pthread_mutex_lock(&opd_lock);
    const char *missing=opd.sequence ? NULL : opd.bound ? "Waiting for OPD" : "No OPD source";
    if(o==options+OPD_SOURCE) {
        o->action_text=missing ? missing : "OPD received";
        pthread_mutex_unlock(&opd_lock);
        return;
    }
    if(missing || o->value<0 || o->value>=(int)o->choice_count) o->value=0;
    if(o==options+OPD_SCOPE) opd.mode=o->value;
    else opd.curve=o->value;
    pthread_mutex_unlock(&opd_lock);
    if(missing) (void)pilot_ui_show_text(missing,2000);
}

int pilot_monitor_submit_opd_v1(const PilotMonitorOpdFrameV1 *f,uint16_t *panel,size_t capacity)
{
    if(!f || !f->grid || !f->sequence || !panel || capacity<PILOT_OPD_PIXELS*sizeof *panel) return 0;
    uintptr_t src=(uintptr_t)f->grid,dst=(uintptr_t)panel;
    if(dst%_Alignof(uint16_t) || capacity>UINTPTR_MAX-dst || f->bytes>UINTPTR_MAX-src ||
       (src<dst ? dst-src<f->bytes : src-dst<capacity)) return 0;
    if(pthread_mutex_trylock(&opd_lock)) return 0;
    int drawn=0;
    uint32_t delta=f->sequence-opd.sequence;
    PilotMeterScope scope;
    if(opd.bound && (!opd.sequence || (delta && delta<=UINT32_MAX/2 &&
       f->cols==opd.cols && f->rows==opd.rows)) &&
       pilot_meter_scope(f->grid,f->bytes,f->cols,f->rows,opd.curve,&scope)) {
        opd.cols=f->cols;
        opd.rows=f->rows;
        opd.sequence=f->sequence;
        if(opd.mode!=OPD_OFF) {
            opd_panel(&scope,opd.mode,panel);
            drawn=1;
        }
    }
    pthread_mutex_unlock(&opd_lock);
    return drawn;
}
