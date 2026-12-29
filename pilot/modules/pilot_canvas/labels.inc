/* Independent ASCII labels share a single producer layer. Only the presenter
 * expires timed labels; no timer thread and no Sony text-object access. */
typedef struct { char tag[24],text[33]; int x,y,scale; uint64_t until; } Label;
static Label labels[4];
static PilotCanvas *label_canvas;
static pthread_mutex_t label_lock=PTHREAD_MUTEX_INITIALIZER;
static int label_timer;
static uint64_t boot_ms(void) {
    struct timespec now;
    return clock_gettime(CLOCK_BOOTTIME,&now)?0:(uint64_t)now.tv_sec*1000+now.tv_nsec/1000000;
}
static PilotStatus redraw_labels(void) {
    int n=0,timed=0;
    for(unsigned i=0;i<4;i++) if(labels[i].tag[0]) { n++; timed|=!!labels[i].until; }
    __atomic_store_n(&label_timer,timed,__ATOMIC_RELEASE);
    if(!n) {
        if(label_canvas) pilot_canvas_destroy_v1(label_canvas);
        label_canvas=NULL; return PILOT_STATUS_OK;
    }
    if(!label_canvas) label_canvas=pilot_canvas_create_v1(640,480,PILOT_CANVAS_BACKEND_RECT);
    if(!label_canvas) return PILOT_STATUS_CONFLICT;
    pilot_canvas_clear_v1(label_canvas,0);
    for(unsigned i=0;i<4;i++) {
        const Label *l=labels+i;
        if(*l->tag) pilot_canvas_draw_osd_text_v1(label_canvas,l->x,l->y,l->scale,0xffffffff,0xd0182228,l->text);
    }
    PilotStatus rc=pilot_canvas_commit_v1(label_canvas);
    if(rc==PILOT_STATUS_NOT_FOUND) {
        pilot_canvas_destroy_v1(label_canvas); label_canvas=NULL;
        memset(labels,0,sizeof labels); __atomic_store_n(&label_timer,0,__ATOMIC_RELEASE);
    }
    return rc;
}
static void expire_labels(void) {
    if(!__atomic_load_n(&label_timer,__ATOMIC_ACQUIRE) || pthread_mutex_trylock(&label_lock)) return;
    uint64_t now=boot_ms(); int changed=0;
    for(unsigned i=0;i<4;i++) if(labels[i].until && now>=labels[i].until) { labels[i]=(Label){0}; changed=1; }
    if(changed) redraw_labels();
    pthread_mutex_unlock(&label_lock);
}
CANVAS_PUBLIC PilotStatus pilot_canvas_text_set_v1(const char *tag,int x,int y,int w,int h,const char *text,uint32_t duration) {
    if(!tag || !*tag || strlen(tag)>=sizeof labels[0].tag || !text || !*text || strlen(text)>32 ||
       x<0 || y<0 || w<6 || h<7 || x>640-w || y>480-h) return PILOT_STATUS_INVALID_ARGUMENT;
    int width=(int)strlen(text)*6;
    for(const unsigned char *p=(const unsigned char *)text;*p;p++) {
        const uint8_t *g=glyph(*p);
        if(*p!=' ' && !memcmp(g,(uint8_t[7]){0},7)) return PILOT_STATUS_UNSUPPORTED;
    }
    if(width>w) return PILOT_STATUS_RANGE;
    int scale=limit(w/width,1,limit(h/7,1,4));
    uint64_t now=boot_ms();
    if(duration && !now) return PILOT_STATUS_SYSTEM;
    pthread_mutex_lock(&label_lock);
    Label *slot=NULL;
    for(int i=0;i<4;i++) {
        if(!strcmp(labels[i].tag,tag)) { slot=labels+i; break; }
        if(!*labels[i].tag && !slot) slot=labels+i;
    }
    PilotStatus rc=PILOT_STATUS_CONFLICT;
    if(slot) {
        Label saved=*slot;
        *slot=(Label){.x=x,.y=y,.scale=scale,.until=duration?now+duration:0};
        strcpy(slot->tag,tag); strcpy(slot->text,text);
        rc=redraw_labels();
        if(rc && rc!=PILOT_STATUS_NOT_FOUND) { *slot=saved; redraw_labels(); }
    }
    pthread_mutex_unlock(&label_lock);
    return rc;
}
CANVAS_PUBLIC PilotStatus pilot_canvas_text_clear_v1(const char *tag) {
    if(!tag || !*tag) return PILOT_STATUS_INVALID_ARGUMENT;
    pthread_mutex_lock(&label_lock);
    PilotStatus rc=PILOT_STATUS_NOT_FOUND;
    for(int i=0;i<4;i++) if(!strcmp(labels[i].tag,tag)) { labels[i]=(Label){0}; rc=redraw_labels(); break; }
    pthread_mutex_unlock(&label_lock);
    return rc;
}
CANVAS_PUBLIC PilotStatus pilot_canvas_text_clear_all_v1(void) {
    pthread_mutex_lock(&label_lock);
    memset(labels,0,sizeof labels); redraw_labels();
    pthread_mutex_unlock(&label_lock);
    return PILOT_STATUS_OK;
}
