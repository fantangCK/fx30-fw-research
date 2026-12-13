#include <assert.h>
#include <stdint.h>
#define SLOT_COUNT 6
static int building_list, cur_level;
static uint8_t level_count[]={4,5,6};
static uint32_t slot_visible(uint32_t slot)
{
    return slot < (building_list ? SLOT_COUNT : level_count[cur_level]);
}
static uint32_t slot_visible_0(void) { return slot_visible(0); }
static uint32_t slot_visible_1(void) { return slot_visible(1); }
static uint32_t slot_visible_2(void) { return slot_visible(2); }
static uint32_t slot_visible_3(void) { return slot_visible(3); }
static uint32_t slot_visible_4(void) { return slot_visible(4); }
static uint32_t slot_visible_5(void) { return slot_visible(5); }

int main(void) {
  uint32_t (*f[])(void)={slot_visible_0,slot_visible_1,slot_visible_2,slot_visible_3,slot_visible_4,slot_visible_5};
  for(cur_level=0;cur_level<3;cur_level++) {
    building_list=0;
    for(int i=0;i<6;i++) assert(f[i]() == (i<4+cur_level));
    building_list=1;
    for(int i=0;i<6;i++) assert(f[i]());
    building_list=0;
    for(int i=0;i<6;i++) assert(f[i]() == (i<4+cur_level));
  }
}
