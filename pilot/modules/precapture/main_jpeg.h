#pragma once
#include <stddef.h>
#include <string.h>

/* Envelope checks for a single interleaved baseline JPEG. Walk marker lengths
 * so an EXIF thumbnail cannot stand in for the full image. This is not a
 * decoder: the producer must certify completion, source and selected size. */
static inline int fx_main_jpeg(const unsigned char *p,size_t n,unsigned width,unsigned height)
{
    if(!p || n<4 || p[0]!=0xff || p[1]!=0xd8 || !width || !height) return 0;
    int frame=0,qt=0,ht=0;
    size_t i=2;
    while(i<n) {
        if(p[i++]!=0xff) return 0;
        while(i<n && p[i]==0xff) ++i;
        if(n-i<3) return 0;
        unsigned marker=p[i++],len=p[i]*256u+p[i+1];
        if(len<2 || len>n-i) return 0;
        const unsigned char *seg=p+i;
        i+=len;
        switch(marker) {
        case 0xdb: if(len<67) return 0; qt=1; break;
        case 0xc4: if(len<20) return 0; ht=1; break;
        case 0xdd: if(len!=4) return 0; break;
        case 0xc0:
            if(frame || len!=17 || seg[2]!=8 || seg[7]!=3 ||
               seg[3]*256u+seg[4]!=height || seg[5]*256u+seg[6]!=width) return 0;
            frame=1; break;
        case 0xda: {
            if(!frame || !qt || !ht || len!=12 || seg[2]!=3 || seg[9] || seg[10]!=63 || seg[11]) return 0;
            size_t start=i;
            while(i<n) {
                const unsigned char *ff=memchr(p+i,0xff,n-i);
                if(!ff) return 0;
                i=(size_t)(ff-p)+1;
                while(i<n && p[i]==0xff) ++i;
                if(i==n) return 0;
                unsigned m=p[i++];
                if(m==0xd9) return i==n && ff>p+start;
                if(m && (m<0xd0 || m>0xd7)) return 0;
            }
            return 0;
        }
        default: if(marker!=0xfe && (marker<0xe0 || marker>0xef)) return 0;
        }
    }
    return 0;
}
