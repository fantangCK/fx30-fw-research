#ifndef RAMFX_OG_OUTPUT_SITES_H
#define RAMFX_OG_OUTPUT_SITES_H
/* FX30 6.01 L16/L17, outsz2560_fx30_v1. */
enum { SITE_COUNT = 1, SITE_PAGE_COUNT = 1 };
struct site { unsigned addr,page; unsigned char stock[4],target[4]; };
static const unsigned site_pages[] = {0x155d000};
static const struct site expected_sites[] = {
    {0x155d444,0,{0,0x0f,0x70,0x08},{0,0x0f,0,0x0a}}
};
struct guard { unsigned page,pos,count; unsigned char stock[32]; };
static const struct guard guards[] = {
    {0,0x43c,8,{0,0x0f,0x70,0x08,0x3e,0x04,0,0}},
    {0,0x448,4,{0xd9,0x02,0,0}}
};
#endif