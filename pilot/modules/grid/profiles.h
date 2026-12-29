#pragma once
#include "geometry.h"
#include <stddef.h>
/* File format G1: three named, fixed-size records. No boot-time enable bit. */
typedef struct { char name[16]; Grid grid; } GridPreset;
typedef struct { char version[2]; GridPreset presets[3]; uint8_t check; } GridBook;
_Static_assert(sizeof(GridBook)==102,"Grid preset format");
static inline uint8_t grid_check(const GridBook *b) {
    uint8_t crc=0;
    for(size_t i=0;i<offsetof(GridBook,check);i++) {
        crc^=((const unsigned char *)b)[i];
        for(int j=0;j<8;j++) crc=(uint8_t)((crc<<1)^((crc&128)?7:0));
    }
    return crc;
}
static inline int grid_book_valid(const GridBook *b) {
    if(memcmp(b->version,"G1",2) || b->check!=grid_check(b)) return 0;
    for(int i=0;i<3;i++) {
        const GridPreset *p=b->presets+i;
        if(!grid_valid(&p->grid) || !*p->name || !memchr(p->name,0,sizeof p->name)) return 0;
        for(const char *c=p->name;*c;c++) if(*c<32 || *c>126) return 0;
    }
    return 1;
}
static inline GridBook grid_defaults(void) {
    GridBook b={.version={'G','1'}};
    for(int i=0;i<3;i++) { b.presets[i].name[0]='A'+i; b.presets[i].grid=grid_default(); }
    b.check=grid_check(&b);
    return b;
}
