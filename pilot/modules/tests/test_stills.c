#include "../stills/pilot_stills.c"
#include <assert.h>
#include <stdio.h>
static unsigned mode, primary=1, raw=5, drive, speed=2, writes, reject_speed;
static const volatile uint32_t *get_mode(void) { return &mode; }
static unsigned slot(void) { return primary; }
static unsigned get_raw(void) { return raw; }
static unsigned get_drive(void) { return drive; }
static unsigned get_speed(void) { return speed; }
static unsigned format; /* 0=RAW only .. 3+=JPEG/HEIF: never A000 */
static unsigned get_format(void) { return format; }
static void set_raw(unsigned v) { ++writes; raw = v; }
static void set_drive(unsigned v) { ++writes; drive = v; }
static void set_speed(unsigned v) { ++writes; if (!reject_speed) speed = v; }
/* ADC14 cross-module stub: resolved through dlsym(RTLD_DEFAULT) exactly like
 * the real pilot_adc14.so. Needs -rdynamic at link time. */
static int adc_calls[16], adc_ncalls, adc_fail;
int pilot_adc14_change(unsigned m)
{
    if (adc_ncalls < 16) adc_calls[adc_ncalls++] = (int)m;
    return adc_fail ? -3 : 1;
}
static void pick(unsigned row, int value)
{
    PilotUiOption *opt = options+row;
    opt->value = value;
    opt->on_change(opt,opt->user);
}
int main(void)
{
    assert(pilot_module_init(NULL) == PILOT_STATUS_INVALID_ARGUMENT);
    camera.mode=get_mode; camera.primary=slot; camera.raw=get_raw;
    camera.drive=get_drive; camera.speed=get_speed; camera.format=get_format;
    camera.set_raw=set_raw; camera.set_drive=set_drive; camera.set_speed=set_speed;
    mode=1; pick(0,1); pick(1,2); assert(!writes);
    mode=0; primary=0; pick(0,1); assert(!writes);
    primary=1; pick(0,0); pick(1,0); assert(!writes && options[0].value==2 && options[1].value==1);
    pick(0,-1); pick(1,6); assert(!writes);
    pick(0,1); assert(raw==1); pick(0,3); assert(raw==0);
    /* lossless then uncompressed: both force the A000 row */
    assert(adc_ncalls==2 && adc_calls[0]==4 && adc_calls[1]==4);
    pick(1,2); assert(!drive); pick(0,1);
    for (int i=2;i<=5;++i) { pick(1,i); assert(drive==1 && speed==(unsigned)i-2); }
    pick(0,3); assert(raw==1);
    pick(1,1); assert(!drive && speed==3);
    pick(2,1); assert(raw==5 && !drive && speed==2 && !drive_saved && !first_raw);
    /* restoring compressed RAW reverts the selector to stock */
    assert(adc_ncalls==4 && adc_calls[2]==4 && adc_calls[3]==3);
    drive=1; pick(1,1); pick(0,3); assert(raw==0 && !drive);
    pick(2,1); assert(raw==5 && drive && !drive_saved && !first_raw);
    assert(adc_ncalls==6 && adc_calls[4]==4 && adc_calls[5]==3);
    drive=0;
    reject_speed=1; pick(1,2); assert(!drive && speed==2 && !drive_saved);
    reject_speed=0; pick(1,2); speed=1; unsigned before=writes;
    pick(2,1); assert(writes==before && drive && speed==1);
    drive=7; pick(1,1); assert(writes==before);
    raw=99; pick(0,1); assert(writes==before);
    /* unsupported drive states are never clobbered for normalization;
     * the sync fails before ever reaching the CP write */
    raw=5; unsigned w3=writes; int n6=adc_ncalls;
    pick(0,1); assert(raw==1 && writes==w3+1 && adc_ncalls==n6);
    drive=0;
    /* ADC14 failure does not roll back the RAW write (ramfx semantic),
     * it only marks the action unavailable. */
    raw=5; adc_fail=1; unsigned w2=writes;
    pick(0,1); assert(raw==1 && writes==w2+1);
    assert(adc_ncalls==7 && adc_calls[6]==4);
    adc_fail=0; pick(0,2); assert(raw==5);
    assert(adc_ncalls==8 && adc_calls[7]==3);
    /* JPEG/HEIF formats never opt into A000 even with lossless RAW selected */
    format=3; pick(0,1); assert(raw==1);
    assert(adc_ncalls==9 && adc_calls[8]==3);
    format=0;
    puts("OK: still menu, guards, four speeds, readback, rollback, external edits, adc14 linkage");
}
