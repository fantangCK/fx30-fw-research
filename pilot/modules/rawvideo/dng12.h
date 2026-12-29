// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "rawvideo.h"
#include <string.h>

static int valid_format(const FxRawFormat *f)
{
    if(!f || !f->width || !f->height || ((f->width|f->height)&1) ||
       f->width>8192 || f->height>8192 || f->stride<f->width || f->stride>16384 ||
       f->black>=f->white || f->white>4095 || !f->fps_den || f->fps_den>1000000 ||
       f->fps_num<f->fps_den || f->fps_num>120*f->fps_den) return 0;
    /* Either diagonal must be the two greens, the other red and blue. */
    unsigned g=f->cfa[0]==1 ? 0 : 1;
    if(f->cfa[g]!=1 || f->cfa[3-g]!=1 || f->cfa[1-g]==1 ||
       f->cfa[1-g]+f->cfa[2+g]!=2) return 0;
    for(unsigned i=0;i<3;i++) if(!f->neutral[i]) return 0;
    int64_t m[9];
    for(unsigned i=0;i<9;i++) {
        m[i]=f->xyz_to_camera[i];
        if(m[i]<-100000 || m[i]>100000) return 0;
    }
    return m[0]*(m[4]*m[8]-m[5]*m[7])-m[1]*(m[3]*m[8]-m[5]*m[6])+
           m[2]*(m[3]*m[7]-m[4]*m[6])!=0;
}

static void le16(uint8_t *p,uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static void le32(uint8_t *p,uint32_t v) { le16(p,(uint16_t)v); le16(p+2,(uint16_t)(v>>16)); }
enum { DNG_HEADER=4096 };
/* Single uncompressed CFA strip. TIFF metadata is LE, sub-byte samples MSB first.
 * IFD0 at 8, variable data at 512. No embedded A7M4 calibration or mode IDs. */
static void make_header(uint8_t h[DNG_HEADER],const FxRawFormat *f)
{
    enum { BYTE=1, ASCII=2, SHORT=3, LONG=4, RATIONAL=5, SRATIONAL=10 };
    const char make[]="SONY", model[]="ILME-FX30", unique[]="Sony ILME-FX30";
    memset(h,0,DNG_HEADER);
    h[0]=h[1]='I'; le16(h+2,42); le32(h+4,8);
    uint32_t cfa=0;
    for(unsigned i=0;i<4;i++) cfa|=(uint32_t)f->cfa[i]<<(8*i);
    const struct { uint16_t tag,type; uint32_t count,value; } tags[]={
        {254,LONG,1,0},{256,LONG,1,f->width},{257,LONG,1,f->height},
        {258,SHORT,1,12},{259,SHORT,1,1},{262,SHORT,1,32803},
        {271,ASCII,sizeof make,512},{272,ASCII,sizeof model,528},
        {273,LONG,1,DNG_HEADER},{274,SHORT,1,1},{277,SHORT,1,1},
        {278,LONG,1,f->height},{279,LONG,1,f->width*f->height*3/2},
        {284,SHORT,1,1},{33421,SHORT,2,0x00020002},{33422,BYTE,4,cfa},
        {50706,BYTE,4,0x0401},{50707,BYTE,4,0x0301},
        {50708,ASCII,sizeof unique,544},{50710,BYTE,3,0x020100},{50711,SHORT,1,1},
        {50714,SHORT,1,f->black},{50717,LONG,1,f->white},
        {50721,SRATIONAL,9,576},{50728,RATIONAL,3,648},
        {50778,SHORT,1,21},{51044,SRATIONAL,1,672}
    };
    enum { N=sizeof tags/sizeof tags[0] };
    _Static_assert(10+12*N+4<=512,"IFD overlap");
    le16(h+8,N);
    for(unsigned i=0;i<N;i++) {
        uint8_t *p=h+10+12*i;
        le16(p,tags[i].tag); le16(p+2,tags[i].type);
        le32(p+4,tags[i].count); le32(p+8,tags[i].value);
    }
    memcpy(h+512,make,sizeof make); memcpy(h+528,model,sizeof model);
    memcpy(h+544,unique,sizeof unique);
    for(unsigned i=0;i<9;i++) {
        le32(h+576+8*i,(uint32_t)f->xyz_to_camera[i]); le32(h+580+8*i,10000);
    }
    for(unsigned i=0;i<3;i++) {
        le32(h+648+8*i,f->neutral[i]); le32(h+652+8*i,f->neutral[1]);
    }
    le32(h+672,f->fps_num); le32(h+676,f->fps_den);
}
