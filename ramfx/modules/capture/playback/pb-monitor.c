#define _GNU_SOURCE
#include <stdint.h>
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/types.h>
#include "pb-monitor.h"
/* Read-only, opt-in MoviePlayer observation. No callback changes or persistent writes. */
#include <stdatomic.h>
#include <fcntl.h>
struct pb_event {
    uint32_t active, id, code, pad;
    uintptr_t callback;
};
static uintptr_t *pb_object;
static void *pb_callback;
static int pb_fd;

#if defined(__GLIBC__) && defined(__aarch64__)
__asm__(".symver pthread_create,pthread_create@GLIBC_2.17");
__asm__(".symver pthread_detach,pthread_detach@GLIBC_2.17");
#endif
struct pb_summary {
    unsigned seen, first_code, changed_code, stopped, at_stop, play_ticks;
    unsigned states, speeds, ticks, changes;
    uint32_t last_state, last_speed;
    uint64_t last_time;
};
static void pb_sample(struct pb_summary *r,uint32_t state,uint32_t speed,uint64_t timestamp)
{
    if (!r->ticks || r->last_state!=state)
        r->states=(r->states<<4)|(state<15?state:15);
    if (!r->ticks || r->last_speed!=speed)
        r->speeds=(r->speeds<<8)|(speed&255);
    if (r->ticks && r->last_time!=timestamp) ++r->changes;
    r->last_state=state;
    r->last_speed=speed;
    r->last_time=timestamp;
    ++r->ticks;
}
/* Never dereference a transient player-owned object. Only accept samples
   with the expected callback, active flag and stable object pointer. */
static void pb_observe(struct pb_summary *r, unsigned state)
{
    if (r->stopped) return;
    if (state==2) ++r->play_ticks;
    if (!state && !r->play_ticks) return;
    struct pb_event event;
    uintptr_t obj=__atomic_load_n(pb_object,__ATOMIC_ACQUIRE);
    if (obj && !(obj&7) && obj<((uintptr_t)1<<48) &&
        pread(pb_fd,&event,sizeof(event),(off_t)obj)==sizeof(event) &&
        obj==__atomic_load_n(pb_object,__ATOMIC_ACQUIRE) &&
        (event.active&255) && event.callback==(uintptr_t)pb_callback) {
        if (!r->seen) r->first_code=event.code;
        else if (!r->changed_code && event.code && event.code!=r->first_code)
            r->changed_code=event.code;
        ++r->seen;
        if (state==7) r->at_stop=event.code;
    }
    if (state==7) r->stopped=1;
}
static struct pb_summary pb_result;
static atomic_int pb_running, pb_cancel;
static atomic_flag pb_lock=ATOMIC_FLAG_INIT;
static void *pb_lib;
static uint32_t *pb_status_ptr, *pb_speed_ptr;
static uint64_t *pb_time_ptr;
static void *pb_monitor(void *unused)
{
    (void)unused;
    struct pb_summary r={0};
    for (unsigned i=0;i<3000 && !atomic_load(&pb_cancel);++i) {
        pb_sample(&r,__atomic_load_n(pb_status_ptr,__ATOMIC_RELAXED),
                  __atomic_load_n(pb_speed_ptr,__ATOMIC_RELAXED),
                  __atomic_load_n(pb_time_ptr,__ATOMIC_RELAXED));
        pb_observe(&r,r.last_state);
        if (!atomic_flag_test_and_set(&pb_lock)) {
            pb_result=r;
            atomic_flag_clear(&pb_lock);
            if (r.stopped) break;
        }
        usleep(20000);
    }
    close(pb_fd);
    dlclose(pb_lib);
    atomic_store(&pb_running,0);
    return NULL;
}
const char *pb_toggle_trace(void)
{
    int stopped=0;
    if (!atomic_compare_exchange_strong(&pb_running,&stopped,1)) {
        atomic_store(&pb_cancel,1);
        return "Trace Stopping";
    }
    pb_lib=dlopen("/usr/lib/libmpr.so",RTLD_NOLOAD|RTLD_LAZY);
    if (!pb_lib) goto fail;
    pb_status_ptr=dlsym(pb_lib,"_ZN3mpr11MoviePlayer7s_stateE");
    pb_speed_ptr=dlsym(pb_lib,"_ZN3mpr11MoviePlayer16s_currentPbSpeedE");
    pb_time_ptr=dlsym(pb_lib,"_ZN3mpr11MoviePlayer8s_pbTimeE");
    char *start=dlsym(pb_lib,"_ZN3mpr11MoviePlayer14s_pbStartParamE");
    pb_callback=dlsym(pb_lib,"_ZN3mpr11MoviePlayer19PlayingMovieErrorCbEjj");
    pb_object=start ? (uintptr_t *)(start+0x90) : NULL;
    if (pb_callback && pb_object && !((uintptr_t)pb_object&7) && pb_status_ptr && pb_speed_ptr && pb_time_ptr &&
        !((uintptr_t)pb_status_ptr&3) && !((uintptr_t)pb_speed_ptr&3) &&
        !((uintptr_t)pb_time_ptr&7)) {
        pb_fd=open("/proc/self/mem",O_RDONLY|O_CLOEXEC);
        if (pb_fd<0) { dlclose(pb_lib); goto fail; }
        pb_result=(struct pb_summary){0};
        atomic_store(&pb_cancel,0);
        pthread_t t;
        if (!pthread_create(&t,NULL,pb_monitor,NULL)) {
            pthread_detach(t);
            return NULL;
        }
        close(pb_fd);
    }
    dlclose(pb_lib);
fail:
    atomic_store(&pb_running,0);
    return "Trace Unavailable";
}
void pb_trace_labels(char text[][32])
{
    if (atomic_flag_test_and_set(&pb_lock)) return;
    struct pb_summary r=pb_result;
    atomic_flag_clear(&pb_lock);
    if (!r.ticks && !atomic_load(&pb_running)) return;
    if (r.seen) snprintf(text[0],32,"E%X>%X S%X",r.first_code,r.changed_code,r.at_stop);
    else snprintf(text[0],32,"%s",r.ticks?"No Event Data":"Trace Ready");
    snprintf(text[3],32,"%s",atomic_load(&pb_running)?"Stop Trace":"Start Trace");
    snprintf(text[4],32,"State %08X",r.states);
    snprintf(text[5],32,"V%08X P%u N%u",r.speeds,r.play_ticks,r.seen);
}

