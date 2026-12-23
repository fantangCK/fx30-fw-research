#include <stdint.h>
#include <string.h>
static const uint8_t index601[52]={
    0,2,4,0,0,0,6,2,0,0,1,0,32,17,18,35,0,0,19,37,16,1,3,5,0,0,
    0,7,3,0,0,0,32,17,18,35,0,0,19,37,16,8,14,10,12,9,15,11,13,19,0,0
};
static const char *looks_state(const uint8_t window[128])
{
    return memcmp(window+30,index601,sizeof index601) ? "Index differs" : "Stock index";
}
