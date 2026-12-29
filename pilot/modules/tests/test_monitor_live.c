/* Use a real worker with a fake UI heartbeat. A parked or detached overlay
 * must not keep sampling. Mode changes and Off must fence in-flight reads. */
#define main monitor_fixture_main
#include "test_monitor.c"
#undef main
static uint64_t pulse;
static int live_blit(uint64_t h,const uint16_t *p,unsigned w,unsigned height) {
    __atomic_store_n(&pulse,0,__ATOMIC_RELEASE);
    return mock_blit(h,p,w,height);
}
static uint64_t mock_tick(uint64_t layer) { assert(layer==17); return __atomic_load_n(&pulse,__ATOMIC_ACQUIRE); }
static void beat(void) { __atomic_add_fetch(&pulse,1,__ATOMIC_RELEASE); }
static void pause_ms(unsigned ms) {
    struct timespec delay={ms/1000,(long)(ms%1000)*1000000};
    nanosleep(&delay,NULL);
}
static int wait_for(unsigned n,int stop) {
    for(int i=0;i<100;i++) {
        pthread_mutex_lock(&opd_delivery);
        int ready=stop ? !live.running : presented>=n;
        pthread_mutex_unlock(&opd_delivery);
        if(ready) return 1;
        pause_ms(10);
    }
    return 0;
}
int main(void) {
    mock_canvas.tick=mock_tick; mock_canvas.blit=live_blit;
    static const PilotCpMemApi cp={.struct_size=sizeof cp,.read=mock_read};
    PilotApi api={.abi_version=PILOT_ABI_VERSION,.struct_size=sizeof api,
                  .feature_flags=PILOT_FEATURE_CP_MEMORY,.cp_mem=&cp};
    assert(pilot_module_init(&api)==PILOT_STATUS_OK && !reads);
    set(OPD_SCOPE,OPD_LUMA);
    static uint16_t dark[PILOT_OPD_PIXELS];
    memcpy(dark,last,sizeof dark);
    pause_ms(300);
    assert(presented==1 && reads==10);
    memset(sample,2,sizeof sample);
    beat();assert(wait_for(2,0));
    assert(memcmp(last,dark,sizeof dark) && reads==20);
    pause_ms(300);assert(presented==2 && reads==20);
    set(OPD_SCOPE,OPD_WAVE);
    beat();assert(wait_for(4,0));
    set(OPD_SCOPE,OPD_OFF);beat();assert(wait_for(0,1));
    assert(!visible && reads==30);
    set(OPD_SCOPE,OPD_PARADE);
    bad_fw=1;beat();assert(wait_for(0,1));
    assert(!visible && !pilot_monitor_opd_source_v1());
    bad_fw=0;set(OPD_SCOPE,OPD_LUMA);
    assert(visible);pilot_monitor_bind_opd_v1(1);beat();assert(wait_for(0,1));
    assert(!visible);
    puts("OK: OPD worker, LCD backpressure, live brightness, stop, firmware guard and rebind");
    return 0;
}
