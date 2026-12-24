#include "sensor-params.h"
/* Fixed FX30 6.01 parameter records, never a sensor readback. */
static int param_guard(void *ctx, adc14_stable_reader read_line)
{
    int rc = controller_guard(ctx, read_line);
    if (rc != 1) return rc;
    unsigned char buf[128];
    if (read_line(ctx,0x13bd9c0,buf,128)!=1) return -2;
    if (trace_word(buf+52)!=0x13bd9fc || trace_word(buf+60)!=0xd12078 ||
        trace_word(buf+64)!=31 || trace_word(buf+68)!=0xd10d68 ||
        trace_word(buf+76)!=0x20d93a4) return -4;
    if (read_line(ctx,0xd10dc0,buf,64)!=1) return -2;
    return trace_word(buf+12)==0xa000 && trace_word(buf+16)==0xa100 ? 1 : -5;
}
unsigned char param_pair[768];
static int param_read(struct dma *d)
{
    int rc = param_guard(d,read_matrix);
    if (rc!=1) return rc;
    /* lines() reads twice. Both 352-byte records fit in these 12 lines. */
    if (read_matrix(d,0x20db600,param_pair,sizeof param_pair)!=1) return -2;
    rc = param_guard(d,read_matrix);
    if (rc!=1) return rc;
    return trace_word(param_pair+4+0x24)==0xa000 &&
           trace_word(param_pair+4+352+0x24)==0xa100 ? 1 : -6;
}
#ifdef RAMFX_PARAMS_V6
#include "sensor-delta.h"
#endif
void ramfx_param_snapshot(char labels[4][32])
{
    memset(labels,0,128);
#ifdef RAMFX_PARAMS_V6
    delta_count=delta_page=0;
#endif
    int rc=run_cp_session(0,NULL,param_read);
    if (rc!=1) {
        strcpy(labels[0],rc==-2 ? "Read unstable/failed" : rc==-3 ? "Controller mismatch" :
               rc==-4 ? "Layout mismatch" : rc==-5 ? "Index mismatch" :
               rc==-6 ? "Record ID mismatch" : "CP busy/setup failed");
        strcpy(labels[3],"No valid pair");
        return;
    }
    const unsigned char *a=param_pair+4, *b=a+352;
#ifndef RAMFX_PARAMS_V6
    unsigned diff=0;
    for (unsigned i=0;i<352;i++) diff+=a[i]!=b[i];
#endif
    snprintf(labels[0],32,"A000 [25] +12h = %u",(unsigned)a[0x12]);
    snprintf(labels[1],32,"A100 [26] +12h = %u",(unsigned)b[0x12]);
#ifdef RAMFX_PARAMS_V6
    param_compare(labels);
#else
    snprintf(labels[2],32,"+28h %08X / %08X",trace_word(a+40),trace_word(b+40));
    snprintf(labels[3],32,"Diff %u/352  Table only",diff);
#endif
}

