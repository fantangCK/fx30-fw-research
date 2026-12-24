#include "sensor-trace.h"
/* Read-only CP shadow trace. No worker access to camera UI objects. */
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#if defined(__aarch64__) && defined(__GLIBC__)
__asm__(".symver pthread_create,pthread_create@GLIBC_2.17");
__asm__(".symver pthread_detach,pthread_detach@GLIBC_2.17");
#endif

#ifdef RAMFX_SELECT_V7
#include "sensor-selector.h"
#endif
#ifdef RAMFX_WATCH_V8
#define TRACE_SECONDS 15
#else
#define TRACE_SECONDS 8
#endif
struct trace_result {
#ifdef RAMFX_WATCH_V8
    unsigned count_a0, count_a1, back_ms, back_seen, invalid;
#endif
#ifdef RAMFX_SELECT_V7
    struct selector_sample select[3];
    int select_guard;
#endif
    unsigned polls, errors, changes, hits, hints, elapsed;
    int first, last, status;
#ifdef RAMFX_TRACE_V4
    unsigned mode, index, marker, mode_ms, mode_errors, mode_reads, mode_hits;
    int controller;
#endif
#ifdef RAMFX_TRACE_V3
    unsigned ref_first, ref_last, ref_count, ref_errors, ref_changes, ref_ms;
    unsigned near_ref, near_ms, shadow_ms, near_valid;
    int guard;
#endif
};
static struct trace_result trace_result;
static atomic_int trace_active, trace_stop;
static long trace_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) return -1;
    return t.tv_sec*1000L + t.tv_nsec/1000000;
}

#ifdef RAMFX_TRACE_V4
/* Stock singleton 8e77fc, vtable 8e7806. 352c54 stores the request,
 * 352c68 the lookup index. Neither proves physical sensor acceptance. */
static unsigned trace_word(const unsigned char *p)
{
    unsigned v;
    memcpy(&v,p,4);
    return v;
}
static int controller_guard(void *ctx, adc14_stable_reader read_line)
{
    unsigned char buf[64];
    if (read_line(ctx,0x13bd0c0,buf,64)!=1) return -2;
    if (trace_word(buf+24)!=0x13bd364) return -3;
    if (read_line(ctx,0x13bd340,buf,64)!=1) return -2;
    return trace_word(buf+36)==0xd10c4c ? 1 : -3;
}
static void sample_controller(struct trace_result *r, void *ctx,
                              adc14_stable_reader read_line, unsigned marker)
{
    unsigned char buf[64];
    if (r->controller!=1 || r->mode_errors>=4) return;
    if (read_line(ctx,0x13bd880,buf,64)!=1) { ++r->mode_errors; return; }
    unsigned id=trace_word(buf+24), idx=buf[36];
    ++r->mode_reads;
    unsigned bit = id==0xa000 && idx==25 ? 1 : id==0xa100 && idx==26 ? 2 : 0;
    /* Keep the first matched pair, otherwise the last candidate observation. */
    if (!r->mode_hits) {
        r->mode=id; r->index=idx; r->marker=marker; r->mode_ms=r->elapsed;
    }
#ifdef RAMFX_WATCH_V8
    /* Ordered controller samples only. Never combine a Shadow and a Drive hit. */
    if (bit==1) ++r->count_a0;
    else if (bit==2) {
        ++r->count_a1;
        if (r->count_a0 && !r->back_seen) {
            r->back_ms=r->elapsed;
            r->back_seen=1;
        }
    } else if (id==0xa000 || id==0xa100) ++r->invalid;
#endif
    r->mode_hits |= bit;
}
#endif

/* Poll command 0001. Recheck all seven on a new candidate, including
 * retries after torn reads. A marker alone never counts as a match. */
static int trace_poll(struct trace_result *r, void *ctx, adc14_stable_reader read_line)
{
    unsigned char buf[64], data[7];
    if (read_line(ctx, 0x1123dc0, buf, 64) != 1) return -2;
    if (buf[40] != 1 || buf[41]) return -3;
    int v = buf[42];
#ifdef RAMFX_WATCH_V8
    int previous=r->last;
#endif
    if (!r->polls) r->first = v;
    else if (v != r->last) ++r->changes;
    r->last = v;
    ++r->polls;
#ifdef RAMFX_WATCH_V8
    /* Poll independently of Shadow every fifth poll; also sample candidate edges. */
    if (r->polls%5==1 || ((v==1 || v==2) && v!=previous))
        sample_controller(r,ctx,read_line,v);
#endif
    if (v != 1 && v != 2) return 0;
    unsigned bit = 1u << (v-1);
    r->hints |= bit;
#if defined(RAMFX_TRACE_V4) && !defined(RAMFX_WATCH_V8)
    if (!(r->mode_hits & bit) && r->mode_reads<16) sample_controller(r,ctx,read_line,v);
#endif
    if (r->hits & bit) return 0;
    int rc = sensor_shadow(ctx, read_line, data);
    if (rc < 0) return rc;
    if (data[0] != v) return -4;
    if (rc == 10+v) r->hits |= bit;
    return 0;
}

#ifdef RAMFX_TRACE_V3
/* The sync comparison record is NOT a live request or a hardware readback.
 * Check the stock copy routine and getter before reading its first word. */
static int sync_guard(void *ctx, adc14_stable_reader read_line)
{
    static const unsigned char code[] = {
        0x4d,0xf6,0x28,0x51,0xc0,0xf2,0x2d,0x11,0x81,0xe8,0x0c,0x50,
        0x80,0xbd,0x4d,0xf6,0x28,0x50,0xc0,0xf2,0x2d,0x10,0x70,0x47
    };
    unsigned char buf[128];
    if (read_line(ctx,0xa89e80,buf,128)!=1) return -2;
    return memcmp(buf+46,code,sizeof code) ? -3 : 1;
}
static void sync_sample(struct trace_result *r, void *ctx, adc14_stable_reader read_line,
                        unsigned ms, int near_hit)
{
    unsigned char buf[64];
    if (read_line(ctx,0x12ddd00,buf,64)!=1) { ++r->ref_errors; return; }
    unsigned v;
    memcpy(&v,buf+40,sizeof v);
    if (!r->ref_count) r->ref_first=v;
    else if (v!=r->ref_last && !r->ref_changes++) r->ref_ms=ms;
    r->ref_last=v;
    ++r->ref_count;
    if (near_hit) { r->near_ref=v; r->near_ms=ms; r->near_valid=1; }
}
#endif
static int trace_run(struct dma *d)
{
    struct trace_result *r = &trace_result;
    long start = trace_ms();
    if (start < 0) return -5;
#ifdef RAMFX_TRACE_V3
    if (atomic_load(&trace_stop)) return 2;
    r->guard=sync_guard(d,read_matrix);
#ifdef RAMFX_TRACE_V4
    r->controller=controller_guard(d,read_matrix);
#ifdef RAMFX_SELECT_V7
    r->select_guard=selector_guard(d,read_matrix);
    if (r->select_guard==1 && !atomic_load(&trace_stop)) selector_read(&r->select[0],d,read_matrix);
#endif
#endif
#endif
    for (unsigned i=0; i<TRACE_SECONDS*200; ++i) {
        long now = trace_ms();
        if (now < start) return -5;
        r->elapsed = (unsigned)(now-start);
        if (atomic_load(&trace_stop)) return 2;
        if (now-start >= TRACE_SECONDS*1000) break;
#ifdef RAMFX_TRACE_V3
        unsigned before=r->hits;
#endif
        int rc = trace_poll(r, d, read_matrix);
        if (rc < 0) {
            ++r->errors;
            if (rc == -3 || r->errors >= 32) return rc;
        }
#ifdef RAMFX_TRACE_V3
        /* Finish the seven-field check before any extra DMA. Times are
         * poll start and subsequent reference read start, not shutter time. */
        int hit=!before && r->hits;
        if (hit) r->shadow_ms=r->elapsed;
        if (r->guard==1 && r->ref_errors<4 && (hit || i%10==0) && !atomic_load(&trace_stop)) {
            long stamp=trace_ms();
            if (stamp<start) return -5;
            if (stamp-start<TRACE_SECONDS*1000) sync_sample(r,d,read_matrix,(unsigned)(stamp-start),hit);
        }
#endif
#ifdef RAMFX_SELECT_V7
        if (hit && r->select_guard==1 && !atomic_load(&trace_stop)) selector_read(&r->select[1],d,read_matrix);
#endif
        if (nanosleep(&(struct timespec){0,5000000}, NULL)) return -5;
    }
#ifdef RAMFX_SELECT_V7
    if (r->select_guard==1 && !atomic_load(&trace_stop)) selector_read(&r->select[2],d,read_matrix);
#endif
    return 1;
}
static void *trace_worker(void *unused)
{
    (void)unused;
    trace_result.status = run_cp_session(0, NULL, trace_run);
    atomic_store(&trace_active, 0);
    return NULL;
}
int ramfx_trace_busy(void) { return atomic_load(&trace_active); }
/* Called exclusively on the menu thread. Read results only after publication. */
void ramfx_trace_menu(int action, char labels[4][32])
{
#ifdef RAMFX_TRACE_V3
    static int details;
    if (action==0) details=0;
#ifdef RAMFX_SELECT_V7
    if (action==5 && !ramfx_trace_busy()) details=(details+1)%4;
#elif defined(RAMFX_TRACE_V4)
    if (action==5 && !ramfx_trace_busy()) details=(details+1)%3;
#else
    if (action==5 && !ramfx_trace_busy()) details=!details;
#endif
#endif
    if (action == 0 && !atomic_exchange(&trace_active, 1)) {
        pthread_t thread;
        trace_result = (struct trace_result){0};
        atomic_store(&trace_stop, 0);
        if (pthread_create(&thread, NULL, trace_worker, NULL)) {
            trace_result.status = -6;
            atomic_store(&trace_active, 0);
        } else pthread_detach(thread);
    }
    if (action == 1) atomic_store(&trace_stop, 1);
    memset(labels, 0, 4*32);
    if (ramfx_trace_busy()) {
        strcpy(labels[0], atomic_load(&trace_stop) ? "Stopping" : "Running: shoot now");
        snprintf(labels[1],32,"Reopen after %ds",TRACE_SECONDS);
        return;
    }
    struct trace_result r = trace_result;
    const char *state = r.status == 1 ? "Done" : r.status == 2 ? "Stopped" :
        r.status == -1 ? "CP busy/setup failed" : r.status == -3 ? "Guard mismatch" :
        r.status == -5 ? "Clock error" : r.status == -6 ? "Thread failed" :
        r.status == 0 ? "Idle" : "Read limit";
    snprintf(labels[0],32,"%s %ums",state,r.elapsed);
    if (r.polls) snprintf(labels[1],32,"%02X > %02X  Changes %u",r.first,r.last,r.changes);
    else strcpy(labels[1],"No samples");
    static const char *const names[] = {"None","A000","A100","Both"};
    snprintf(labels[2],32,"Shadow %s / Hint %s",names[r.hits],names[r.hints]);
#ifdef RAMFX_TRACE_V3
    snprintf(labels[3],32,"Reads %u Err %u >Sync",r.polls,r.errors);
#ifdef RAMFX_SELECT_V7
    if (details==3) { snprintf(labels[3],32,"Reads %u Err %u >Back",r.polls,r.errors); return; }
#ifdef RAMFX_WATCH_V8
    if (!details) {
        unsigned errors=r.errors+r.mode_errors+r.invalid;
        snprintf(labels[1],32,"Drive A000:%u A100:%u",r.count_a0,r.count_a1);
        if (r.back_seen) snprintf(labels[2],32,"A000>A100 poll %ums",r.back_ms);
        else if (r.status!=1 || r.controller!=1 || errors || !r.mode_reads || r.elapsed<15000)
            strcpy(labels[2],"UNKNOWN");
        else strcpy(labels[2],r.count_a0 ? "No return observed" : "No A000 observed");
        snprintf(labels[3],32,"S:%s Err:%u >Sync",names[r.hits],errors);
        return;
    }
#endif
    if (!details && r.select_guard) {
        if (r.select_guard==1) selector_labels(r.select,labels);
        else strcpy(labels[1],r.select_guard==-3?"Selector guard mismatch":"Selector read failed");
        if (r.select_guard==1 && !r.hits) strcpy(labels[2],"No full Shadow hit");
        snprintf(labels[3],32,"S:%s D:%s >Sync",names[r.hits],names[r.mode_hits]);
    }
#endif
    if (!details) return;
    if (r.guard!=1 || !r.ref_count) {
        strcpy(labels[0],r.guard==-3 ? "Sync guard mismatch" :
               r.guard==-2 ? "Sync guard read failed" : "Sync Ref unavailable");
    } else snprintf(labels[0],32,"Ref %08X > %08X",r.ref_first,r.ref_last);
    if (r.ref_changes) snprintf(labels[1],32,"Chg %u first %ums",r.ref_changes,r.ref_ms);
    else strcpy(labels[1],r.ref_count>1 ? "No observed Ref change" : "Insufficient Ref data");
    if (r.near_valid) snprintf(labels[2],32,"%ums>%ums %08X",r.shadow_ms,r.near_ms,r.near_ref);
    else strcpy(labels[2],r.hits ? "Hit: Ref unavailable" : "No full Shadow hit");
#ifdef RAMFX_TRACE_V4
    snprintf(labels[3],32,"Ref %u Err %u >Drive",r.ref_count,r.ref_errors);
    if (details!=2) return;
    if (r.mode_reads) {
        snprintf(labels[0],32,"ID %08X Index %u",r.mode,r.index);
        snprintf(labels[1],32,"Poll %ums Marker %02X",r.mode_ms,r.marker);
    } else {
        strcpy(labels[0],r.controller==-3 ? "Drive guard mismatch" :
               r.controller==-2 ? "Drive guard read failed" : "No drive sample");
        strcpy(labels[1],"ID unknown");
    }
    snprintf(labels[2],32,"ID+Index %s",names[r.mode_hits]);
#ifdef RAMFX_SELECT_V7
    snprintf(labels[3],32,"Drive %u Err %u >Stats",r.mode_reads,r.mode_errors);
#else
    snprintf(labels[3],32,"Drive %u Err %u >Back",r.mode_reads,r.mode_errors);
#endif
#else
    snprintf(labels[3],32,"Ref %u Err %u >Back",r.ref_count,r.ref_errors);
#endif
#else
    snprintf(labels[3],32,"Reads %u  Errors %u",r.polls,r.errors);
#endif
}

