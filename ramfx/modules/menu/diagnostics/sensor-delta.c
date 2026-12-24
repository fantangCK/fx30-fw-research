#include "sensor-delta.h"
#include <stdio.h>
#include <string.h>
#ifdef RAMFX_PARAMS_V6
/* Positions where the two stock calculator outputs differ, not RAM values. */
static const unsigned short stock_delta[] = {
    0x12,0x25,0x28,0x29,0x2c,0x34,0x35,0x38,0x44,0x84,0x9c,
    0xb0,0xb1,0xb4,0xb5,0xbc,0xbd,0xbe,0xc6,0xc8,0xca,0xcb,0xd0,0xd1,0xd2,
    0xdc,0xdd,0xe8,0xe9,0xea,0xeb,0xec,0xed,0xee,0xef,0xf0,0xf1,
    0x114,0x115,0x118,0x119,0x120,0x121,0x12a,0x12c,0x12e,0x12f,
    0x134,0x135,0x136,0x140,0x141,0x14c,0x14d,0x14e,0x150,0x151,0x152,0x154,0x155
};
static unsigned short delta_offsets[352];
static unsigned delta_count, delta_page;
/* Menu thread only. Page changes never re-read the camera. + means a new
 * unequal pair; - means a formerly unequal pair is equal. Values A000:A100. */
void param_compare(char labels[4][32])
{
    delta_count=delta_page=0;
    unsigned k=0, added=0, removed=0;
    const unsigned char *a=param_pair+4, *b=a+352;
    for (unsigned i=0;i<352;i++) {
        int expected=k<sizeof(stock_delta)/sizeof(stock_delta[0]) && stock_delta[k]==i;
        k+=expected;
        if ((a[i]!=b[i])==expected) continue;
        if (expected) removed++; else added++;
        delta_offsets[delta_count++]=i;
    }
    snprintf(labels[2],32,"+28h %X/%X  Diff %u",trace_word(a+40),trace_word(b+40),k+added-removed);
    snprintf(labels[3],32,"New %u Lost %u %s",added,removed,delta_count?">Bytes":"Same mask");
}
void ramfx_param_next(char labels[4][32])
{
    static char summary[4][32];
    if (!delta_count) return;
    if (!delta_page) memcpy(summary,labels,sizeof summary);
    unsigned first=delta_page*9;
    if (first>=delta_count) {
        memcpy(labels,summary,sizeof summary);
        delta_page=0;
        return;
    }
    memset(labels,0,sizeof summary);
    for (unsigned j=0;j<9 && first+j<delta_count;j++) {
        unsigned off=delta_offsets[first+j];
        unsigned x=param_pair[4+off], y=param_pair[356+off];
        snprintf(labels[j/3]+9*(j%3),12,"%c%03X%02X%02X ",x==y?'-':'+',off,x,y);
    }
    ++delta_page;
    snprintf(labels[3],32,"%u/%u A000:A100 %s",delta_page,(delta_count+8)/9,
             first+9>=delta_count?">Back":">Next");
}
#endif

