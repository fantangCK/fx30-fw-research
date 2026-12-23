// SPDX-License-Identifier: GPL-3.0-only
// FX30 6.01 only. Serialized by the OG lock. Data layout from tables.py.
#define _POSIX_C_SOURCE 200809L
#include <string.h>
#include "og-output-cp.c"
#include "og4-data.h"
#include "og-ntsc.h"
extern int ramfx_og_region(void);
static int sensor_region=-1;
#include "og57-data.h"
/* Blob selection is latched: it may only change while nothing is applied,
 * so a restore always uses the same tables as the matching apply. */
extern int ramfx_og4_owned(void);
static int og57_sel;
static u8 raw[(unsigned)END>(unsigned)END57?END:END57];
static unsigned sel_ap(void){return og57_sel?AP57:AP;}
static unsigned sel_lm(void){return og57_sel?LM57:LM;}
static unsigned sel_end(void){return og57_sel?END57:END;}
static const u8 *sel_packed(void){return og57_sel?packed57:packed;}
int ramfx_og57_select(int on){
    if(ramfx_og4_owned())return -1;
    sensor_region=ramfx_og_region();
    if((unsigned)sensor_region>1)return -1;
    og57_sel=!!on;
    return 0;
}
int ramfx_og57_selected(void){return og57_sel;}
static int unpack(void){
    const u8 *pk=sel_packed();
    unsigned sz=og57_sel?sizeof packed57:sizeof packed;
    unsigned end=sel_end();
    unsigned j=0;
    for(unsigned i=0;i<sz;){
        u8 b=pk[i++];
        if(b==255){
            if(i==sz)return 0;
            unsigned n=pk[i++];
            if(n){
                if(sz-i<2 || n>end-j)return 0;
                unsigned dist=pk[i]+256u*pk[i+1];
                i+=2;
                if(!dist || dist>j)return 0;
                while(n--){raw[j]=raw[j-dist];j++;}
                continue;
            }
        }
        if(j>=end)return 0;
        raw[j++]=b;
    }
    return j==end;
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
#ifdef RAMFX_OG_MSC_TEST
/* FW 6.01, 46d2ec/46d300. Sequential samples, not a crash history. */
/* Diagnostic reads only. Keep full-line equality for all patch transactions. */
static int refresh_field(struct dma *d,u32 addr,unsigned off,unsigned len,u32 *value){
    u8 first[64],second[64];
    for(unsigned pass=0;pass<2;pass++){
        for(unsigned i=0;i<64;i++)d->buf[i]=pass?(u8)~first[i]:0xa5;
        barrier();
        if(transfer(0,addr,d->phys,64))return -1;
        barrier();
        for(unsigned i=0;i<64;i++)(pass?second:first)[i]=d->buf[i];
    }
    if(memcmp(first+off,second+off,len))return -2;
    *value=first[off];
    if(len==4)*value=word(first+off);
    if(len==2)*value|=(u32)first[off+1]<<8;
    int changed=memcmp(first,second,64)!=0;
    /* 46d424: sequence reference; 46d496: last successful L0 output. */
    if(addr==0x01571dc0){
        if(memcmp(first+0x28,second+0x28,4))changed|=2;
        if(memcmp(first+0x3c,second+0x3c,4))changed|=4;
    }
    return changed;
}
static int refresh_sample(struct dma *d){
    u32 count,flags;
    int r=refresh_field(d,0x01571dc0,0x34,4,&count);
    if(r<0)return r==-1?-2:-3;
    if(count>0xffff)return -4;
    int f=refresh_field(d,0x0155d500,0x2f,1,&flags);
    if(f<0)return f==-1?-5:-6;
    /* 46d476 sets the transient request, 46d484 sets its companion. */
    u32 lost;
    int l=refresh_field(d,0x01615400,0x11,2,&lost);
    if(l<0)return l==-1?-7:-8;
    unsigned bits=(!!(lost&255)) | ((!!(lost>>8))<<1);
    return (int)((count<<8)|flags|((r&1)<<24)|(f<<25)|((r>>1)<<26)|(bits<<28));
}
int ramfx_refresh_sample(void){return run_cp_session(0,NULL,refresh_sample);}
#endif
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
    /* Restore with the same timing table even if the UI has changed. */
    int region=ramfx_og4_owned()?sensor_region:ramfx_og_region();
    if((unsigned)region>1)return 0;
    for(int r=9;r<14;r++,p+=52){
        int found=0;
        for(u32 j=0;j<n;j++)if(word(q+j*4)==word(p)){
            if(found++)return 0;
            const u8 *rec=region?p+4:ntsc_records[r-9];
            rows[r]=(struct row){base+j*352,24,rec,rec+24};
        }
        if(!found)return 0;
    }
    return p==raw+sel_ap();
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
int sensor(struct dma *d,int op){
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
    /* Skip the libmpr playback rows for 5.7K on apply, verify and restore. */
    unsigned limit=og57_sel?sel_lm():sel_end();
    for(u8 *p=raw+sel_ap();p<raw+limit;){
        u32 n=p[4],change=p[5];
        struct row s={word(p),n,p+6,p+6+(change?n:0)};
        if(!match(m,s,p>=raw+sel_lm(),from?s.to:s.from))return -1;
        if(change)rows[count++]=s;
        p+=6+n*(1+change);
    }
    if(op>=2)return 0;
    int order[560],done=0;
    for(int k=0;k<count;k++){
        int i=op?k:count-1-k;
        struct row s=rows[i];
        int lm=s.from>=raw+sel_lm();
        if(!match(m,s,lm,from?s.to:s.from))goto undo;
        order[done++]=i;
        if(!put(m,s,lm,op?s.to:s.from))goto undo;
    }
    return 0;
undo:;
    int bad=0;
    while(done){
        struct row s=rows[order[--done]];
        bad|=!put(m,s,s.from>=raw+sel_lm(),from?s.to:s.from);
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

#include "../../features.h"
#include "../../adc14/adc14.h"
static int read_matrix(void *ctx, unsigned address, u8 *out, unsigned size)
{
    return lines(ctx, address, size, out);
}

#ifdef RAMFX_SENSOR_LAB
#include "../../../menu/diagnostics/sensor-shadow.inc"
#ifdef RAMFX_SENSOR_TRACE
#include "../../../menu/diagnostics/sensor-trace.inc"
#ifdef RAMFX_PARAMS_V5
#include "../../../menu/diagnostics/sensor-params.inc"
#endif
#endif
static unsigned char sensor_result[7];
static int read_sensor_shadow(struct dma *d)
{
    return sensor_shadow(d, read_matrix, sensor_result);
}
int ramfx_sensor_snapshot(unsigned char out[7])
{
    int rc = run_cp_session(0, NULL, read_sensor_shadow);
    if (rc >= 0) memcpy(out, sensor_result, 7);
    return rc;
}
#endif
static int adc14_read(struct dma *d)
{
    return ramfx_adc14_bridge(d, read_matrix);
}

int ramfx_adc14_probe(void)
{
    return run_cp_session(0, NULL, adc14_read);
}

static int replace_matrix(void *ctx, unsigned address, const u8 *expected,
                          const u8 *desired, unsigned size)
{
    struct dma *d = ctx;
    if (!lines(d, address, size, line) || memcmp(line, expected, size)) return 0;
    if (!memcmp(expected, desired, size)) return 1;
    for (unsigned i = 0; i < size; ++i) d->buf[i] = desired[i];
    barrier();
    int error = transfer(1, d->phys, address, size);
    barrier();
    return !error && lines(d, address, size, line) && !memcmp(line, desired, size);
}

static int adc_control(struct dma *d) { return ramfx_adc14_transaction(d, 1, read_matrix, replace_matrix); }
static int adc_candidate(struct dma *d) { return ramfx_adc14_transaction(d, 2, read_matrix, replace_matrix); }
static int adc_restore_selector(struct dma *d) {
    static const unsigned a[]={0x457314u,0x4aaa9cu};
    static const unsigned char from[]={0x4f,0xf4,0x20,0x45,0x4f,0xf4,0x20,0x46};
    static const unsigned char to[]={0x4f,0xf4,0x21,0x45,0x4f,0xf4,0x21,0x46};
    unsigned char line[4];
    for (unsigned i=0; i<2; ++i) {
        if (!lines(d, a[i], 4, line)) return -2;
        if (!memcmp(line, to+i*4, 4)) continue;
        if (memcmp(line, from+i*4, 4)) return -2;
        for (unsigned j=0; j<4; ++j) d->buf[j] = to[i*4+j];
        barrier();
        if (transfer(1, d->phys, a[i], 4) || !lines(d, a[i], 4, line) || memcmp(line, to+i*4, 4)) return -3;
    }
    return 1;
}
static int adc_restore(struct dma *d) {
    int rc = ramfx_adc14_transaction(d, 3, read_matrix, replace_matrix);
    if (rc < 0) return rc;
    /* Matrix restoration may have written already. Never retry this phase. */
    rc = adc_restore_selector(d);
    return rc == -2 ? -3 : rc;
}
static int adc_force_selector(struct dma *d) {
    static const unsigned a[]={0x457314u,0x4aaa9cu};
    static const unsigned char from[]={0x4f,0xf4,0x21,0x45,0x4f,0xf4,0x21,0x46};
    static const unsigned char to[]={0x4f,0xf4,0x20,0x45,0x4f,0xf4,0x20,0x46};
    unsigned char line[8];
    int wrote = 0;
    for(unsigned i=0;i<2;++i) {
        if(!lines(d,a[i],4,line)) return wrote ? -3 : -2;
        /* Idempotent: Uncompressed and Lossless both request A000. */
        if(!memcmp(line,to+i*4,4)) continue;
        if(memcmp(line,from+i*4,4)) return -3;
        for(unsigned j=0;j<4;++j) { d->buf[j]=to[i*4+j]; }
        barrier();
        wrote = 1;
        if(transfer(1,d->phys,a[i],4)||!lines(d,a[i],4,line)||memcmp(line,to+i*4,4)) return -3;
    }
    return 1;
}
int ramfx_adc14_change(unsigned mode)
{
    if (mode < 1 || mode > 4) return -1;
    if (mode==4) return run_cp_session(0,NULL,adc_force_selector);
    return run_cp_session(0, NULL, mode == 1 ? adc_control : mode == 2 ? adc_candidate : adc_restore);
}

#ifdef RAMFX_LOOK_TONE
const char *ramfx_check_looks(void)
{
    ramfx_cl_reset_failure();
    run_cp(-1, NULL);
    return ramfx_cl_failure();
}
#elif defined(RAMFX_LOOK_CHECK)
#include "../../menu/diagnostics/look-check.inc"
const char *ramfx_check_looks(void)
{
    return run_cp(-1, NULL) ? "Check Read Failed" : look_check_text;
}
#endif

int select_matrix(struct dma *d, int pack)
{
#ifdef RAMFX_LOOK_TONE
    return ramfx_tone_transaction(d, pack, read_matrix, replace_matrix);
#else
#ifdef RAMFX_LOOK_CHECK
    if (pack == -1) return check_look_tables(d, read_matrix);
#endif
    return ramfx_cl_transaction(d, pack, read_matrix, replace_matrix);
#endif
}

int ramfx_cl_select(int pack)
{
#ifdef RAMFX_DIAGNOSTICS
    ramfx_cl_reset_failure();
    int rc = run_cp(pack, NULL);
    if (!rc) ramfx_cl_mark_success();
    return rc;
#else
    return run_cp(pack, NULL);
#endif
}
