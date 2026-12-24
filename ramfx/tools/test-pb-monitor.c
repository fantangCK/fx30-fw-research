#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <assert.h>
static uint32_t state, speed;
static uint64_t stamp;
static int missing;
static uintptr_t start[19];
static int marker;
static void *lookup(void *h,const char *s) {
    assert(h && strstr(s,"MoviePlayer"));
    if (missing) return NULL;
    if (strstr(s,"s_state")) return &state;
    if (strstr(s,"s_currentPbSpeed")) return &speed;
    if (strstr(s,"s_pbStartParam")) return start;
    if (strstr(s,"PlayingMovieErrorCb")) return &marker;
    return &stamp;
}
#define dlopen(path,flags) ((void*)1)
#define dlsym lookup
#define dlclose(h) ((void)0)
#include "../modules/capture/playback/pb-monitor.h"
int main(void) {
    struct pb_summary r={0};
    pb_sample(&r,0,0,0);
    pb_sample(&r,1,1,10);
    pb_sample(&r,1,1,10);
    pb_sample(&r,2,3,20);
    assert(r.states==0x12 && r.speeds==0x103 && r.changes==2);
    struct pb_event ev={.active=1,.callback=(uintptr_t)&marker};
    pb_fd=open("/proc/self/mem",O_RDONLY);
    pb_callback=&marker; pb_object=&start[18];
    start[18]=8; pb_observe(&r,2); assert(!r.seen);
    start[18]=(uintptr_t)&ev;
    pb_observe(&r,2); ev.code=2; pb_observe(&r,7);
    ev.code=4; pb_observe(&r,2);
    assert(r.stopped && r.changed_code==2 && r.at_stop==2 && r.seen==2);
    close(pb_fd);
    missing=1;
    assert(pb_toggle_trace() && !atomic_load(&pb_running));
    missing=0;
    for(int i=0;i<2;i++) {
        assert(!pb_toggle_trace());
        usleep(80000);
        __atomic_store_n(&state,2,__ATOMIC_RELAXED);
        __atomic_store_n(&speed,3,__ATOMIC_RELAXED);
        __atomic_store_n(&stamp,100,__ATOMIC_RELAXED);
        usleep(80000);
        assert(pb_toggle_trace());
        for(int j=0;j<100 && atomic_load(&pb_running);j++) usleep(10000);
        assert(!atomic_load(&pb_running));
        char lines[6][32]={0};
        pb_trace_labels(lines);
        assert(pb_result.ticks && pb_result.last_state==2 && pb_result.last_speed==3);
        assert(pb_result.changes==(i==0));
        puts(lines[4]);puts(lines[5]);
    }
}

