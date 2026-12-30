/* Opt-in card diagnostic only. A single worker owns the trace. Never take the
 * provider lock, trigger capture, retain image memory or write during a burst. */
#include "still_cycle.h"
#include "still_cp.h"
#include <stdarg.h>
#include <time.h>

typedef struct {
    uint64_t begin,last_sample,next_cp,quiet,max_gap;
    unsigned keys,full,points,full_points,gaps,dropped;
    int cp_checked,cp_ok;
    CycleCounts latest,last_full,isolated;
    unsigned partial_full,pseudo_valid;
    uint32_t pseudo[2],unsync[8];
    int unsync_valid;
    FxMovieEvidence rec;
    const char *rec_site;
    char previous[256],data[32768];
    size_t used;
} CardTrace;

static void card_line(CardTrace *t,const char *fmt,...) __attribute__((format(printf,2,3)));
static void card_line(CardTrace *t,const char *fmt,...)
{
    /* Fixed budget. No AP chatter can consume the CP reserve. Even CP
     * saturation must leave space for release, verified drain and footer. */
    size_t reserve=12288;
    switch(fmt[0]) {
    case 'D': case 'E': reserve=0;break;
    case 'K': reserve=512;break;
    case 'B': case 'Q': case 'R': reserve=4096;break;
    }
    if(t->used+reserve>=sizeof t->data) {t->dropped++;return;}
    size_t available=sizeof t->data-t->used-reserve;
    va_list args;
    va_start(args,fmt);
    int n=vsnprintf(t->data+t->used,available,fmt,args);
    va_end(args);
    if(n<=0 || (size_t)n>=available) {t->dropped++;return;}
    t->used+=(size_t)n;
}

/* Record the exact double read that decided the guard. Missing values in a
 * failed read are zero-filled, not observations. IDLE marks recovery. */
static void card_rec(CardTrace *t,unsigned us,const char *site,const FxMovieEvidence *e)
{
    if(t->rec_site && !strcmp(t->rec_site,site) && !strcmp(t->rec.reason,e->reason) &&
       t->rec.index==e->index && !memcmp(t->rec.pass,e->pass,sizeof e->pass)) return;
    const uint32_t *a=e->pass[0],*b=e->pass[1];
    card_line(t,"REC %u %s %s %u %u %u %u %u %u %u %u %u\n",us,site,e->reason,e->index,
              a[0],a[1],a[2],a[3],b[0],b[1],b[2],b[3]);
    t->rec=*e;t->rec_site=site;
}

static void card_unsync(CardTrace *t,const PilotApi *api,uintptr_t base,unsigned us,int edge)
{
    uint32_t v[12];
    if(!fx_photo_read_fields(api,base,stat_fields+2,12,v)) {
        if(t->unsync_valid || edge) card_line(t,"GAP_U %u\n",us);
        t->unsync_valid=0;return;
    }
    const uint32_t row[]={v[0],v[1],v[2],v[3],v[7],v[8],v[9],v[10]};
    if(edge || !t->unsync_valid || memcmp(t->unsync,row,sizeof row)) {
        card_line(t,"UNSYNC %u %u %u %u %u %u %u %u %u\n",us,
                  row[0],row[1],row[2],row[3],row[4],row[5],row[6],row[7]);
        memcpy(t->unsync,row,sizeof row);t->unsync_valid=1;
    }
}

static int card_cp_ok(const PilotApi *api)
{
    if(!cycle_verified(api)) return 0;
    /* Also check the three stage descriptors before reading their queues. */
    for(size_t i=0;i<sizeof fx_cp_fields/sizeof *fx_cp_fields;i++) {
        uint32_t code[4];
        if(api->cp_mem->read(fx_cp_fields[i].va,code,sizeof code)!=PILOT_STATUS_OK ||
           memcmp(code,fx_cp_fields[i].expected,sizeof code)) return 0;
    }
    return 1;
}

/* run_002: this tuple persisted through all seven bursts. Neither a
 * standby permit nor a frame receipt. Read only verified scalar counters. */
static int card_range(const FxMovieEvidence *e)
{
    const uint32_t expected[2][4]={{2,0,1,1},{2,0,1,1}};
    return e->index==8 && !strcmp(e->reason,"RANGE") &&
           !memcmp(e->pass,expected,sizeof expected);
}
static void card_isolated(CardTrace *t,const PilotApi *api,uintptr_t base,unsigned us)
{
    uint32_t a[6],b[6];
    FxMovieEvidence after;
    if(!t->cp_ok || !fx_photo_hi_plus(api,base)) return;
    if(api->cp_mem->read(0x1547838,a,sizeof a)!=PILOT_STATUS_OK ||
       api->cp_mem->read(0x1547838,b,sizeof b)!=PILOT_STATUS_OK) {
        t->cp_ok=0;t->dropped++;return;
    }
    if(memcmp(a,b,sizeof a) || fx_movie_input_observe(api,base,NULL,&after)!=FX_MOVIE_UNKNOWN ||
       !card_range(&after)) return;
    CycleCounts *x=&t->isolated;
    if(!x->agreed || x->seq!=a[0] || x->cont!=a[3] || x->exp!=a[5]) {
        card_line(t,"X %u %u %u %u\n",us,a[0],a[3],a[5]);
        *x=(CycleCounts){a[0],a[3],a[5],1};
    }
}

static int card_flush(CardTrace *t,const PilotApi *api,unsigned elapsed)
{
    char line[384];
    int rc=PILOT_STATUS_UNSUPPORTED;
    if((api->feature_flags&PILOT_FEATURE_MODULE_FILES) && api->file &&
       api->file->struct_size>=sizeof *api->file && api->file->append_bytes)
        rc=api->file->append_bytes(api->file,"burst.log",t->data,t->used);
    snprintf(line,sizeof line,"PRETRACE END start_us=%llu duration_us=%u full=%u B=%u Bfull=%u lastSeqID=%u "
             "ContCnt=%u ExpCnt=%u Qfull=%u lastFull=%u/%u/%u gaps=%u dropped=%u max_gap_us=%llu detail=%d",
             (unsigned long long)t->begin,elapsed,t->full,t->points,t->full_points,t->latest.seq,t->latest.cont,
             t->latest.exp,t->partial_full,t->last_full.seq,t->last_full.cont,t->last_full.exp,
             t->gaps,t->dropped,(unsigned long long)t->max_gap,rc);
    int status=api->log->print(line);
    memset(t,0,sizeof *t);
    return rc || status ? -1 : 1;
}

/* Returns 1 on a flushed session, -1 on I/O failure. Edges are sampled
 * separately: CAP can precede AP S2, and a CP/REC gap must not erase CAP. */
static int card_sample(CardTrace *t,const PilotApi *api,uintptr_t base,uint64_t now)
{
    unsigned keys;
    if(!fx_photo_tact_read(api,base,&keys)) {
        if(t->begin) {t->gaps++;t->quiet=0;}
        return 0;
    }
    if(!t->begin && !keys) return 0;
    uint32_t mode;
    if(!fx_photo_read_fields(api,base,photo_fields,1,&mode) || mode!=2) {
        if(t->begin) {t->gaps++;t->quiet=0;}
        return 0;
    }
    if(!t->begin) {
        t->begin=t->last_sample=now;
        card_line(t,"\nPRETRACE BEGIN start_us=%llu v=4\n",(unsigned long long)now);
    }
    unsigned us=(unsigned)(now-t->begin);
    uint64_t gap=now-t->last_sample;
    if(gap>t->max_gap) t->max_gap=gap;
    if(gap>150000) {card_line(t,"GAP %u %llu\n",us,(unsigned long long)gap);t->gaps++;t->quiet=0;}
    t->last_sample=now;
    int edge=t->keys!=keys;
    if(edge) {
        t->full+=!!(keys&FX_PRE_S2) && !(t->keys&FX_PRE_S2);
        t->keys=keys;
        card_line(t,"KEY %u %s LOCK=%u CAP=%u\n",us,keys&FX_PRE_S2?"FULL":keys?"HALF":"RELEASE",
                  !!(keys&FX_PRE_S1),!!(keys&FX_PRE_S2));
    }
    if(keys) t->quiet=0;
    /* Independent double read. P is never joined to a B by timestamp alone. */
    uint32_t pseudo[2];
    if(fx_photo_read_fields(api,base,stat_fields+14,2,pseudo) && pseudo[1]<=1) {
        if(edge || !t->pseudo_valid || memcmp(pseudo,t->pseudo,sizeof pseudo))
            card_line(t,"P %u %u %u\n",us,pseudo[0],pseudo[1]);
        memcpy(t->pseudo,pseudo,sizeof pseudo);t->pseudo_valid=1;
        if(pseudo[0] || pseudo[1]) t->quiet=0;
    } else {
        if(t->pseudo_valid || edge) card_line(t,"GAP_P %u\n",us);
        t->gaps++;t->pseudo_valid=0;t->quiet=0;
    }
    char row[256];
    FxMovieEvidence rec;
    int ap=tact_observe(api,base,row,sizeof row,&rec);
    if(!strncmp(row,"REC_",4)) card_rec(t,us,strstr(row,"AFTER")?"AP_AFTER":"AP_BEFORE",&rec);
    else if(ap>0 && (!t->rec_site || strcmp(t->rec.reason,"IDLE"))) {
        card_rec(t,us,"AP_AFTER",&rec);
        t->next_cp=now; /* first valid sample after a disagreement */
    }
    if(ap>0 && ((row[0]=='1'?FX_PRE_S1:0)|(row[2]=='1'?FX_PRE_S2:0))!=(int)keys)
        ap=tact_label(row,sizeof row,"GAP_EDGE",0);
    if(edge || strcmp(t->previous,row)) {
        card_line(t,"A %u %s\n",us,row);
        strcpy(t->previous,row);
    }
    if(ap<=0) {
        /* Card activity can transiently disagree with the movie model. Keep
         * independent AP ledger evidence labelled, not a valid A/B sample. */
        if((edge || now>=t->next_cp) && !strncmp(row,"REC_UNKNOWN",11)) {
            card_unsync(t,api,base,us,edge);
            if(card_range(&rec)) card_isolated(t,api,base,us);
            t->next_cp=now+40000;
        } else if(strncmp(row,"REC_UNKNOWN",11)) t->unsync_valid=0;
        t->quiet=0;t->gaps++;return 0;
    }
    t->unsync_valid=0;
    if(edge || now>=t->next_cp) {
        t->next_cp=now+((keys&FX_PRE_S2)?40000:120000);
        if(!t->cp_checked) {
            t->cp_checked=1;
            int hi=fx_photo_hi_plus(api,base);
            t->cp_ok=hi && card_cp_ok(api);
            card_line(t,"PROFILE %u %s\n",us,!hi?"AP_ONLY":t->cp_ok?"HI_PLUS":"CP_UNVERIFIED");
        }
        if(t->cp_ok) {
            CycleCounts counters={0};
            int rc=cycle_sample(api,base,keys,row,sizeof row,1,&counters,&rec);
            if(rc<0 && strcmp(rec.reason,"IDLE")) {
                card_rec(t,us,!strcmp(row,"CYCLE_MODE")?"CP_BEFORE":"CP_AFTER",&rec);
                t->quiet=0;
            }
            if(rc>=0 && counters.agreed && (keys&FX_PRE_S2)) t->last_full=counters;
            if(rc>0) {
                card_line(t,"B %u %u %s\n",us,keys,row);
                t->points++;t->full_points+=!!(keys&FX_PRE_S2);t->latest=counters;
            } else {
                if(!rc && counters.agreed) {
                    card_line(t,"Q %u %u %u %u %u\n",us,keys,counters.seq,counters.cont,counters.exp);
                    t->partial_full+=!!(keys&FX_PRE_S2);
                }
                card_line(t,"GAP_B %u %s\n",us,row);t->gaps++;
                if(rc<0 && strcmp(row,"CYCLE_GUARD") && strcmp(row,"CYCLE_MODE")) t->cp_ok=0;
            }
        }
    }
    if(!keys && t->pseudo_valid && !pseudo[0] && !pseudo[1]) {
        FxPhotoLedger ledger;
        unsigned end_keys;
        if(!fx_photo_quiet(api,base,&ledger) || !fx_photo_tact_read(api,base,&end_keys) || end_keys) t->quiet=0;
        else if(fx_movie_input_observe(api,base,NULL,&rec)!=FX_MOVIE_STANDBY) {
            card_rec(t,us,"FLUSH",&rec);t->quiet=0;
        } else if(!t->quiet) t->quiet=now;
        else if(now-t->quiet>=600000) {
            card_line(t,"DRAIN %u %u %u %u %u %u\n",us,(unsigned)(t->quiet-t->begin),
                      ledger.capacity,ledger.alloc,ledger.cp,ledger.mp);
            card_line(t,"END %u full=%u B=%u gaps=%u dropped=%u\n",us,t->full,t->points,t->gaps,t->dropped);
            return card_flush(t,api,us);
        }
    }
    return 0;
}

static void *card_worker(void *unused)
{
    (void)unused;
    static CardTrace t;
    uint64_t boot=0;
    unsigned sessions=0;
    while(sessions<32) {
        struct timespec ts;
        if(clock_gettime(CLOCK_MONOTONIC,&ts)) break;
        uint64_t now=ts.tv_sec*1000000ull+ts.tv_nsec/1000;
        if(!boot) boot=now;
        if(now<boot || (now-boot>=1800000000ull && !t.begin) ||
           (t.begin && (now<t.last_sample || now-t.begin>90000000))) break;
        int rc=card_sample(&t,&camera,appfw_base,now);
        if(rc<0) break;
        sessions+=rc;
        usleep(t.begin?(t.keys?12000:25000):20000);
    }
    return NULL;
}

static void card_trace_start(void)
{
    static pthread_t thread;
    if(!camera.log || !camera.log->print) return;
    if(!appfw_base || !camera.memory_read || pthread_create(&thread,NULL,card_worker,NULL)) {
        camera.log->print("PRETRACE OFF init");return;
    }
    pthread_detach(thread);
    camera.log->print("PRETRACE READY v=4 file=modules/pilot_precapture/burst.log");
}
