#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "../videomodel/fx30_vm_tables.h"
#include "../videomodel/og4_order.h"
int main(void){
    struct vm_patch copy[sizeof OG_AVCAM/sizeof *OG_AVCAM];
    assert(og4_order(copy,OG_AVCAM));
    const uint32_t expected[]={0x477,0x486,0x474,0x47a};
    assert(!memcmp(copy[0].patch,expected,16));
    assert(copy[0].stock==OG_AVCAM[0].stock);
    assert(!memcmp(copy+1,OG_AVCAM+1,sizeof copy-sizeof *copy));
    assert(!og4_order(copy,copy));
    copy[0]=OG_AVCAM[0]; copy[0].len=15;
    assert(!og4_order(copy,copy));
    return 0;
}
