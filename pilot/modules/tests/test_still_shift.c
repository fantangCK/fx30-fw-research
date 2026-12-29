#define _GNU_SOURCE
#include <assert.h>
#include "../precapture/pilot_precapture.c"
#include "../precapture/still_shift.c"

static FxShift q;
static FxRawBatch b;
static FxStillProfile profile={2,1,1,0,1,5,1};
static FxStillPool pool={18,2,4,1};
static uint64_t sid,tick,t;
static FxPreResult sample(unsigned keys)
{
    return pilot_precapture_raw_sample_v1(sid,&profile,&pool,FX_PRE_REQUIRED|keys,++tick,&b);
}
static FxShiftLease lease(unsigned i)
{
    return (FxShiftLease){{15,i,i,900+i},tick,100+i%7,200+i%7};
}
static void arm(void)
{
    assert(sample(0)==FX_PRE_IDLE);
    assert(sample(FX_PRE_S1)==FX_PRE_ARMED);
    t=b.ticket;assert(t && q.ticket==t);
}
static void offer(unsigned i)
{
    assert(sample(FX_PRE_S1)==FX_PRE_ARMED);
    tick+=90909;
    FxShiftLease f=lease(i);
    assert(fx_shift_offer(&q,t,&f,tick,0));
}
static void consume_shift(unsigned action,unsigned i)
{
    FxShiftLease f;
    assert(fx_shift_take(&q,t,&f)==action);
    assert(f.frame.exposure==i && f.work==100+i%7 && f.raw==200+i%7);
    assert(!fx_shift_take(&q,t,&f)); /* no repeated transfer */
    assert(!fx_shift_ack(&q,t+1,&f,1));
    f.raw++;assert(!fx_shift_ack(&q,t,&f,1));f.raw--;
    assert(fx_shift_ack(&q,t,&f,1));assert(!fx_shift_ack(&q,t,&f,1));
}
int main(void)
{
    FxRawBatch begin={.ticket=1,.plan={5,5,4}};
    q.capacity=5;assert(!fx_shift_io(&q,FX_RAW_BEGIN,&begin)); /* no eviction headroom */
    q.capacity=7; /* verified usable leases, excluding pipeline reserve */
    sid=fx_shift_attach(&q);assert(sid);
    options[0].value=1;change(options,NULL);
    options[1].value=9;change(options+1,NULL);
    arm();offer(0);offer(1);
    assert(sample(0)==FX_PRE_REJECTED);
    assert(!pilot_precapture_raw_drain_v1(sid));
    consume_shift(FX_SHIFT_RELEASE,0);consume_shift(FX_SHIFT_RELEASE,1);
    assert(!pilot_precapture_raw_drain_v1(sid)); /* no independent idle proof */
    assert(fx_shift_quiet(&q,t));assert(pilot_precapture_raw_drain_v1(sid));
    arm();
    for(unsigned i=0;i<40;i++) {
        offer(i);
        if(i>=5) consume_shift(FX_SHIFT_RELEASE,i-5);
    }
    FxShiftLease tmp;
    assert(!fx_shift_take(&q,t,&tmp)); /* never emit from S1 */
    assert(sample(FX_PRE_S1)==FX_PRE_ARMED && b.count==5);
    FxRawBatch wrong=b;wrong.trigger_us=tick+1;
    wrong.frames[4].us--; /* stale tail, no partial transfer */
    assert(!fx_shift_io(&q,FX_RAW_SUBMIT,&wrong));
    assert(sample(FX_PRE_S1|FX_PRE_S2)==FX_PRE_QUEUED && b.count==5);
    assert(!fx_shift_io(&q,FX_RAW_SUBMIT,&b));
    uint32_t n=99;
    assert(!fx_shift_seal(&q,t,15,40,&n) && n==0);
    FxShiftLease f=lease(40);
    assert(!fx_shift_follow(&q,t,&f.frame));
    assert(!fx_shift_review(&q,t,15,34,&n));
    for(unsigned i=35;i<40;i++) {
        assert(!fx_shift_review(&q,t,15,i,&n));
        consume_shift(FX_SHIFT_DEVELOP,i);
        assert(fx_shift_review(&q,t,15,i,&n) && n==i-35);
    }
    for(unsigned i=40;i<43;i++) {
        f=lease(i);assert(fx_shift_follow(&q,t,&f.frame));
        assert(!fx_shift_follow(&q,t,&f.frame));
    }
    assert(!fx_shift_quiet(&q,t));
    assert(!fx_shift_seal(&q,t,35,43,&n));assert(!fx_shift_seal(&q,t,15,40,&n));
    assert(fx_shift_seal(&q,t,15,43,&n) && n==8);
    printf("shift: 43 numbered = %u returned + %u admitted (5 pre + 3 post)\n",q.returned,n);
    assert(fx_shift_review(&q,t,15,42,&n) && n==7);
    assert(!fx_shift_review(&q,t,35,42,&n));
    assert(!fx_shift_seal(&q,t,15,43,&n));assert(!fx_shift_follow(&q,t,&f.frame));
    pilot_precapture_cancel_v1(); /* submitted; must never return those leases */
    assert(fx_shift_quiet(&q,t));assert(pilot_precapture_raw_drain_v1(sid));
    arm();offer(0);
    tick++;f=lease(1);f.raw=200; /* alias a live RAW */
    assert(!fx_shift_offer(&q,t,&f,tick,0));
    consume_shift(FX_SHIFT_RELEASE,0);assert(fx_shift_quiet(&q,t));
    assert(pilot_precapture_raw_drain_v1(sid));
    arm();offer(0);offer(1);
    assert(pilot_precapture_raw_sample_v1(sid,&profile,&pool,FX_PRE_REQUIRED|FX_PRE_S2,tick,&b)==FX_PRE_QUEUED);
    consume_shift(FX_SHIFT_RELEASE,1);consume_shift(FX_SHIFT_DEVELOP,0);
    f=lease(2);assert(fx_shift_follow(&q,t,&f.frame));
    assert(!fx_shift_review(&q,t,15,1,&n));assert(fx_shift_review(&q,t,15,2,&n) && n==1);
    assert(fx_shift_seal(&q,t,15,3,&n) && n==2);
    pilot_precapture_cancel_v1();assert(fx_shift_quiet(&q,t));assert(pilot_precapture_raw_drain_v1(sid));
    /* A slow release cannot be charged against the pipeline reserve, even
     * if the AP's logical retention list already removed three entries. */
    arm();for(unsigned i=0;i<7;i++) offer(i);
    tick++;f=lease(7);f.raw=9000;f.work=9001;
    assert(!fx_shift_offer(&q,t,&f,tick,0));
    for(unsigned i=0;i<7;i++) consume_shift(FX_SHIFT_RELEASE,i);
    assert(fx_shift_quiet(&q,t));assert(pilot_precapture_raw_drain_v1(sid));
    /* Both exposures precede S2. Read completions are allowed to overtake
     * each other, but neither development nor recycling can overtake a read. */
    arm();tick++;FxShiftLease a=lease(0);assert(fx_shift_offer(&q,t,&a,tick,1));
    tick++;FxShiftLease z=lease(1);assert(fx_shift_offer(&q,t,&z,tick,1));
    assert(sample(FX_PRE_S2)==FX_PRE_WAIT_READ);uint64_t edge=tick;
    assert(!fx_shift_take(&q,t,&tmp));
    tmp=z;tmp.frame.capture++;assert(!fx_shift_ready(&q,t,&tmp,++tick));
    tmp=z;tmp.work++;assert(!fx_shift_ready(&q,t,&tmp,++tick));
    assert(!fx_shift_ready(&q,t-1,&z,++tick));
    assert(fx_shift_ready(&q,t,&z,++tick));assert(!fx_shift_ready(&q,t,&z,++tick));
    assert(sample(0)==FX_PRE_WAIT_READ && !fx_shift_take(&q,t,&tmp));
    assert(fx_shift_ready(&q,t,&a,++tick));
    assert(sample(0)==FX_PRE_QUEUED && b.count==2 && b.trigger_us==edge);
    consume_shift(FX_SHIFT_DEVELOP,0);consume_shift(FX_SHIFT_DEVELOP,1);
    assert(fx_shift_seal(&q,t,15,2,&n) && n==2);pilot_precapture_cancel_v1();
    assert(fx_shift_quiet(&q,t));assert(pilot_precapture_raw_drain_v1(sid));
    /* Cancellation before the read finishes must not return the slot early. */
    arm();tick++;a=lease(0);assert(fx_shift_offer(&q,t,&a,tick,1));
    assert(sample(0)==FX_PRE_REJECTED && !fx_shift_take(&q,t,&tmp));
    assert(!fx_shift_quiet(&q,t));assert(fx_shift_ready(&q,t,&a,++tick));
    consume_shift(FX_SHIFT_RELEASE,0);assert(fx_shift_quiet(&q,t));
    assert(pilot_precapture_raw_drain_v1(sid));
    /* A pending eviction still consumes its slot even after rolling over.
     * Late completion cannot become an extra submitted exposure. */
    arm();tick++;a=lease(0);assert(fx_shift_offer(&q,t,&a,tick,1));
    for(unsigned i=1;i<=5;i++) offer(i);
    assert(!fx_shift_take(&q,t,&tmp));assert(fx_shift_ready(&q,t,&a,++tick));
    consume_shift(FX_SHIFT_RELEASE,0);
    assert(sample(FX_PRE_S2)==FX_PRE_QUEUED && b.count==5 && b.frames[0].id==2);
    for(unsigned i=1;i<=5;i++) consume_shift(FX_SHIFT_DEVELOP,i);
    assert(fx_shift_seal(&q,t,15,6,&n) && n==5);pilot_precapture_cancel_v1();
    assert(fx_shift_quiet(&q,t));assert(pilot_precapture_raw_drain_v1(sid));
    /* A late completion after the edge deadline only allows reclamation. */
    arm();tick++;a=lease(0);assert(fx_shift_offer(&q,t,&a,tick,1));
    assert(sample(FX_PRE_S2)==FX_PRE_WAIT_READ);tick+=500001;
    assert(!fx_shift_ready(&q,t,&a,tick));consume_shift(FX_SHIFT_RELEASE,0);
    assert(fx_shift_quiet(&q,t));assert(pilot_precapture_raw_drain_v1(sid));
    arm();offer(0);assert(sample(FX_PRE_S2)==FX_PRE_QUEUED);
    assert(fx_shift_take(&q,t,&f)==FX_SHIFT_DEVELOP);
    assert(!fx_shift_ack(&q,t,&f,0)); /* uncertain entry, never retry or recycle */
    assert(!fx_shift_ack(&q,t,&f,1));assert(!fx_shift_take(&q,t,&f));
    assert(!fx_shift_quiet(&q,t));assert(!fx_shift_seal(&q,t,15,1,&n));
    puts("OK: custom shift ownership, no native camera adapter");
}
