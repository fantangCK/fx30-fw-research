#include "../stills/pilot_stills.c"
#include <assert.h>
#include <stdio.h>
static unsigned mode, primary=1, raw=5, drive, speed=2, writes, reject_speed;
static const volatile uint32_t *get_mode(void) { return &mode; }
static unsigned slot(void) { return primary; }
static unsigned get_raw(void) { return raw; }
static unsigned get_drive(void) { return drive; }
static unsigned get_speed(void) { return speed; }
static void set_raw(unsigned v) { ++writes; raw = v; }
static void set_drive(unsigned v) { ++writes; drive = v; }
static void set_speed(unsigned v) { ++writes; if (!reject_speed) speed = v; }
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
    camera.drive=get_drive; camera.speed=get_speed;
    camera.set_raw=set_raw; camera.set_drive=set_drive; camera.set_speed=set_speed;
    mode=1; pick(0,1); pick(1,2); assert(!writes);
    mode=0; primary=0; pick(0,1); assert(!writes);
    primary=1; pick(0,0); pick(1,0); assert(!writes && options[0].value==2 && options[1].value==1);
    pick(0,-1); pick(1,6); assert(!writes);
    pick(0,1); assert(raw==1); pick(0,3); assert(raw==0);
    pick(1,2); assert(!drive); pick(0,1);
    for (int i=2;i<=5;++i) { pick(1,i); assert(drive==1 && speed==(unsigned)i-2); }
    pick(0,3); assert(raw==1);
    pick(1,1); assert(!drive && speed==3);
    pick(2,1); assert(raw==5 && !drive && speed==2 && !drive_saved && !first_raw);
    drive=1; pick(1,1); pick(0,3); assert(raw==0 && !drive);
    pick(2,1); assert(raw==5 && drive && !drive_saved && !first_raw);
    drive=0;
    reject_speed=1; pick(1,2); assert(!drive && speed==2 && !drive_saved);
    reject_speed=0; pick(1,2); speed=1; unsigned before=writes;
    pick(2,1); assert(writes==before && drive && speed==1);
    drive=7; pick(1,1); assert(writes==before);
    raw=99; pick(0,1); assert(writes==before);
    puts("OK: still menu, guards, four speeds, readback, rollback, external edits");
}
