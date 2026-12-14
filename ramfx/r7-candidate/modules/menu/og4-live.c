// SPDX-License-Identifier: GPL-3.0-only
// FX30 6.01 only. Serialized by the OG lock. Data layout from tables.py.
#define _POSIX_C_SOURCE 200809L
#include <string.h>
#include "og-output-cp.c"
#include "og4-data.h"
static u8 raw[END];
static int unpack(void){
    unsigned j=0;
    for(unsigned i=0;i<sizeof packed;){
        u8 b=packed[i++];
        if(b==255){
            if(i==sizeof packed)return 0;
            unsigned n=packed[i++];
            if(n){
                if(sizeof packed-i<2 || n>END-j)return 0;
                unsigned dist=packed[i]+256u*packed[i+1];
                i+=2;
                if(!dist || dist>j)return 0;
                while(n--){raw[j]=raw[j-dist];j++;}
                continue;
            }
        }
        if(j>=END)return 0;
        raw[j++]=b;
    }
    return j==END;
}
static u32 word(const u8 *p){u32 w;memcpy(&w,p,4);return w;}
struct row { u32 a,n; const u8 *from,*to; };
static struct row rows[560];
static u8 line[4096],again[4096];
static int pointer(u32 a){return a>=0x108000 && a<0x10000000 && !(a&3);}
static int lines(struct dma *d,u32 a,u32 n,u8 *out){
    if(a<0x108000 || a>=0x10000000 || n>4096 || n>0x10000000-a)return 0;
    for(int k=0;k<2;k++){
        for(u32 j=0;j<n;j++)d->buf[j]=k?(u8)~out[j]:0xa5;
        barrier();
        if(transfer(0,a,d->phys,n))return 0;
        barrier();
        for(u32 j=0;j<n;j++){
            if(k && out[j]!=d->buf[j])return 0;
            out[j]=d->buf[j];
        }
    }
    return 1;
}
static u8 *fetch(struct dma *d,u32 a,u32 n){
    return pointer(a)&&lines(d,a&~63u,((a&63)+n+63)&~63u,line)?line+(a&63):NULL;
}
static const u8 *offsets;
static int layout(struct dma *d){
    u8 *p=raw;
    for(int i=0;i<9;i++){
        u32 n=word(p+2)>>16;
        rows[i]=(struct row){word(p),n,p+6,p+6+n};
        p+=6+2*n;
    }
    offsets=p;p+=48;
    u8 *q=fetch(d,0x13bd0d8,4);
    if(!q || !pointer(word(q)) || !(q=fetch(d,word(q)+0x690,4)) ||
       !(q=fetch(d,word(q),24)))return 0;
    u32 n=word(q+4),ids=word(q+8),base=word(q+16);
    if(!n || n>64 || !pointer(base) || base+352*n>0x10000000 || !(q=fetch(d,ids,n*4)))return 0;
    for(int r=9;r<14;r++,p+=52){
        int found=0;
        for(u32 j=0;j<n;j++)if(word(q+j*4)==word(p)){
            if(found++)return 0;
            rows[r]=(struct row){base+j*352,24,p+4,p+28};
        }
        if(!found)return 0;
    }
    return p==raw+AP;
}
static int sensor_site(struct dma *d,int i,int from,int put,int undo){
    struct row s=rows[i];
    u32 a=s.a&~63u,lead=s.a-a,n=(lead+(i<9?s.n:352)+63)&~63u;
    if(!lines(d,a,n,line))return 0;
    for(u32 j=0;j<s.n;j++){
        u32 k=lead+(i<9?j:(u32)offsets[2*j]+256u*offsets[2*j+1]);
        u8 x=s.from[j],y=s.to[j],b=line[k];
        if(b!=(from?y:x) && (!undo || b!=(from?x:y)))return 0;
        if(put)line[k]=from?x:y;
    }
    if(!put)return 1;
    if(!lines(d,a,n,again))return 0;
    // Re-read and reject a race including unrelated bytes in the same lines.
    for(u32 j=0;j<s.n;j++){
        u32 k=lead+(i<9?j:(u32)offsets[2*j]+256u*offsets[2*j+1]);
        if(!undo && again[k]!=(from?s.to[j]:s.from[j]))return 0;
        if(undo && again[k]!=s.to[j] && again[k]!=s.from[j])return 0;
        again[k]=line[k];
    }
    if(memcmp(line,again,n))return 0;
    for(u32 j=0;j<n;j++)d->buf[j]=line[j];
    barrier();
    int err=transfer(1,d->phys,a,n);
    barrier();
    return !err && lines(d,a,n,again) && !memcmp(line,again,n);
}
static int sensor(struct dma *d,int op){
    int from=op>=2?op-2:!op;
    if(!unpack() || !layout(d))return -1;
    u32 saved[5];
    for(int i=0;i<14;i++){
        if(i>=9)saved[i-9]=rows[i].a;
        if(!sensor_site(d,i,from,0,0))return -1;
    }
    if(op>=2)return 0;
    int done=0;
    while(done<14){
        if(!layout(d))return -2;
        for(int i=0;i<5;i++)if(saved[i]!=rows[i+9].a)return -2;
        int i=op?done:13-done;
        done++;
        if(!sensor_site(d,i,from,1,0)){
            int bad=0;
            while(done){
                --done;
                if(!layout(d))return -2;
                for(int j=0;j<5;j++)if(saved[j]!=rows[j+9].a)return -2;
                bad|=!sensor_site(d,op?done:13-done,op,1,1);
            }
            return bad?-2:-1;
        }
    }
    return 0;
}
struct ap {volatile u8 *av,*lm; u64 size; int fd,pm;};
#define AVBASE 0x401000000UL
static int match(struct ap *m,struct row s,int lm,const u8 *want){
    u8 b[16];
    if(lm ? s.a+s.n>m->size : s.a<0x390000 || s.a+s.n>0x3cf000)return 0;
    volatile u8 *p=lm?m->lm+s.a:m->av+(s.a-0x390000);
    for(u32 j=0;j<s.n;j++)if(p[j]!=want[j])return 0;
    return lm || (pread(m->fd,b,s.n,AVBASE+s.a)==s.n && !memcmp(b,want,s.n));
}
static int put(struct ap *m,struct row s,int lm,const u8 *want){
    if(lm){
        if(pwrite(m->pm,want,s.n,(off_t)(m->lm+s.a))!=s.n)return 0;
    }else for(u32 j=0;j<s.n;j++)m->av[s.a-0x390000+j]=want[j];
    barrier();
    return match(m,s,lm,want);
}
static int encoder(struct ap *m,int op){
    if(!unpack())return -1;
    int count=0,from=op>=2?op-2:!op;
    for(u8 *p=raw+AP;p<raw+END;){
        u32 n=p[4],change=p[5];
        struct row s={word(p),n,p+6,p+6+(change?n:0)};
        if(!match(m,s,p>=raw+LM,from?s.to:s.from))return -1;
        if(change)rows[count++]=s;
        p+=6+n*(1+change);
    }
    if(op>=2)return 0;
    int order[560],done=0;
    for(int k=0;k<count;k++){
        int i=op?k:count-1-k;
        struct row s=rows[i];
        int lm=s.from>=raw+LM;
        if(!match(m,s,lm,from?s.to:s.from))goto undo;
        order[done++]=i;
        if(!put(m,s,lm,op?s.to:s.from))goto undo;
    }
    return 0;
undo:;
    int bad=0;
    while(done){
        struct row s=rows[order[--done]];
        bad|=!put(m,s,s.from>=raw+LM,from?s.to:s.from);
    }
    return bad?-2:-1;
}
int ramfx_og_encoder(int op){
    struct ap m={.pm=-1};
    FILE *f=fopen("/proc/self/maps","r");
    if(!f)return -1;
    char buf[512],path[256],perm[5];
    u64 a,b,off;
    int matches=0,rc=-1;
    while(fgets(buf,sizeof buf,f)){
        if(sscanf(buf,"%lx-%lx %4s %lx %*s %*s %255s",&a,&b,perm,&off,path)!=5 ||
           off || strcmp(path,"/usr/lib/libmpr.so") || perm[0]!='r' || perm[3]!='p' || b<=a)continue;
        matches++;m.lm=(volatile u8*)a;m.size=b-a;
    }
    fclose(f);
    if(matches!=1)return -1;
    m.fd=open("/dev/mem",op>=2?O_RDONLY:O_RDWR);
    if(m.fd<0)return -1;
    m.av=mmap(NULL,0x3f000,op>=2?PROT_READ:PROT_READ|PROT_WRITE,MAP_SHARED,m.fd,AVBASE+0x390000);
    if(m.av!=MAP_FAILED){
        if(op>=2 || (m.pm=open("/proc/self/mem",O_RDWR))>=0)rc=encoder(&m,op);
        if(m.pm>=0)close(m.pm);
        munmap((void*)m.av,0x3f000);
    }
    close(m.fd);
    return rc;
}
