/* FX30 6.01 ADC14 selector table, ported from the RAMFX formal line.
 * Enum table, not a measurement of ADC bit depth. Verify-before-write;
 * mixed tables are refused outright; a failed transfer may have landed,
 * so nothing is ever blindly retried or rolled back.
 *
 * RAW backend API (linked directly into pilot_raw.so):
 *   int pilot_adc14_probe(void)         state 0..3 or negative
 *   int pilot_adc14_change(unsigned)    mode 3 = restore stock, 4 = force A000
 * Modes 1/2 (control/candidate matrix writes) are not part of the formal
 * user surface; they remain reachable only through the exported function. */
#define _GNU_SOURCE
#include "pilot.h"
#include "../cp_uipc.h"
#include <dlfcn.h>
#include <pthread.h>
#include <string.h>
#include <stddef.h>
#include <time.h>

#if defined(__aarch64__) && defined(__GLIBC__)
__asm__(".symver dlsym,dlsym@GLIBC_2.17");
#endif

static const PilotCpMemApi *cp;
#include "adc14_read.h"
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

#define FX30_CP_UIPC_ROUTE 0x90030001u
#define FX30_CP_UIPC_CMD 0x7eu
#define FX30_CP_UIPC_VER_V4 4u
#define FX30_CP_UIPC_STAT_VA 0x00b79a20u
#define FX30_CP_UIPC_MAGIC 0x50544348u
#define FX30_CP_UIPC_TIMEOUT 1000
#define FX30_CP_UIPC_WAIT_US 1000000u

typedef int (*fx_osal_valloc_fn)(uint32_t route, void **out_msg,
                                 uint32_t size, int32_t timeout);
typedef void (*fx_osal_set_src_fn)(void *msg, uint32_t src);
typedef int (*fx_osal_snd_fn)(uint32_t route, void *msg);
typedef int (*fx_osal_free_fn)(uint32_t route, void *msg);

static fx_osal_valloc_fn g_osal_valloc;
static fx_osal_set_src_fn g_osal_set_src;
static fx_osal_snd_fn g_osal_snd;
static fx_osal_free_fn g_osal_free;
static int g_osal_probe;
static uint32_t g_uipc_seq;

static int read_stable(uint32_t addr,unsigned char *out,unsigned len)
{
    return adc_stable_read(cp,addr,out,len);
}

/* matrix table transaction: modes 1..3, exact ramfx semantics.
 * target = mode1->3 (A100 control), mode2->0 (A000 candidate), mode3->1 (stock). */
static int matrix_transaction(unsigned mode)
{
    unsigned char before[64], after[64], actual[64];
    if (mode < 1 || mode > 3) return -1;
    if (read_stable(ADC_ADDR, before, 64)) return -2;
    int state = decode(before);
    if (state < 0) return state;
    if (state == 2) return -5;               /* mixed: always refused */
    int target = mode == 1 ? 3 : mode == 2 ? 0 : 1;
    if (state == target) return target;
    if (state != 1 && target != 1) return -6; /* only via stock */
    memcpy(after, before, sizeof after);
    after[5] = (unsigned char)(0xa0 + (target >> 1));
    after[9] = (unsigned char)(0xa0 + (target & 1));
    if (!cp || !cp->patch || cp->patch(ADC_ADDR, before, after, 64) != PILOT_STATUS_OK) return -7;
    if (read_stable(ADC_ADDR, actual, 64) || memcmp(actual, after, 64)) return -7;
    return target;
}

static int selector_mode(void) { return adc_selector_snapshot(cp); }

int raw_adc_live(void)
{
    pthread_mutex_lock(&g_lock);
    int mode=selector_mode();
    pthread_mutex_unlock(&g_lock);
    return mode;
}

static void put_le16(unsigned char *p, uint16_t v)
{
    p[0]=(unsigned char)v; p[1]=(unsigned char)(v>>8);
}

static void put_le32(unsigned char *p, uint32_t v)
{
    p[0]=(unsigned char)v; p[1]=(unsigned char)(v>>8);
    p[2]=(unsigned char)(v>>16); p[3]=(unsigned char)(v>>24);
}

static uint32_t get_le32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) |
           ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}

static int osal_resolve(void)
{
    if (g_osal_probe) return g_osal_probe > 0;
    g_osal_valloc=(fx_osal_valloc_fn)dlsym(RTLD_DEFAULT,"osal_valloc_msg_wait");
    g_osal_set_src=(fx_osal_set_src_fn)dlsym(RTLD_DEFAULT,"osal_set_msg_src");
    g_osal_snd=(fx_osal_snd_fn)dlsym(RTLD_DEFAULT,"osal_snd_msg");
    g_osal_free=(fx_osal_free_fn)dlsym(RTLD_DEFAULT,"osal_free_msg");
    g_osal_probe=(g_osal_valloc && g_osal_snd && g_osal_free) ? 1 : -1;
    return g_osal_probe > 0;
}

static void sleep_us(unsigned us)
{
    struct timespec ts;
    ts.tv_sec=us/1000000u;
    ts.tv_nsec=(long)(us%1000000u)*1000L;
    nanosleep(&ts,NULL);
}

static PilotStatus map_uipc_result(uint32_t res)
{
    if (res==0) return PILOT_STATUS_OK;
    if (res==2) return PILOT_STATUS_UNSUPPORTED;
    if (res==4) return PILOT_STATUS_CONFLICT;
    if (res==3 || res==7) return PILOT_STATUS_RANGE;
    return PILOT_STATUS_IO;
}

/* Send both selector bytes as two entries in one UIPC v4 batch.  The CP
 * handler validates all entries, then performs the write pass with CPSID I
 * and one cache-maintenance sequence.  Splitting these sites into separate
 * patch calls leaves a milliseconds-long mixed sync/async selector window. */
static PilotStatus send_selector_batch(const unsigned char next[8], int *ack,
                                       uint32_t *cp_res)
{
    enum { ENTRY_BYTES=8, BATCH_BYTES=8+2*ENTRY_BYTES };
    void *msg=NULL;
    unsigned char *b;
    unsigned char st[16];
    unsigned waited=0;
    uint32_t seq;

    *ack=0; *cp_res=0;
    if (!osal_resolve()) return PILOT_STATUS_UNSUPPORTED;
    seq=++g_uipc_seq;
    if (!seq) seq=++g_uipc_seq;
    if (g_osal_valloc(FX30_CP_UIPC_ROUTE,&msg,BATCH_BYTES,
                      FX30_CP_UIPC_TIMEOUT)!=0 || !msg)
        return PILOT_STATUS_IO;
    if (g_osal_set_src) g_osal_set_src(msg,FX30_CP_UIPC_ROUTE);
    b=(unsigned char *)msg;
    memset(b,0,BATCH_BYTES);
    b[0]=FX30_CP_UIPC_CMD; b[1]=FX30_CP_UIPC_VER_V4;
    put_le32(b+4,seq);
    for (unsigned i=0;i<2;i++) {
        unsigned char *e=b+8+i*ENTRY_BYTES;
        put_le32(e,SEL_ADDR[i]+2);
        put_le16(e+4,2);
        e[6]=next[i*4+2];
        e[7]=next[i*4+3];
    }
    if (g_osal_snd(FX30_CP_UIPC_ROUTE,msg)!=0) {
        (void)g_osal_free(FX30_CP_UIPC_ROUTE,msg);
        return PILOT_STATUS_IO;
    }

    while (waited<FX30_CP_UIPC_WAIT_US) {
        unsigned step=waited<5000u ? 200u : 1000u;
        sleep_us(step); waited+=step;
        if (cp->read(FX30_CP_UIPC_STAT_VA,st,sizeof st)==PILOT_STATUS_OK &&
            get_le32(st)==FX30_CP_UIPC_MAGIC && get_le32(st+4)==seq) {
            *ack=1;
            *cp_res=get_le32(st+8);
            return map_uipc_result(*cp_res);
        }
    }
    return PILOT_STATUS_IO;
}

/* -7: failed but verified restored. -8: uncertain; no automatic retry.
 * -9: no write was attempted because the running CP lacks a verified UIPC bridge. */
static int change_locked(unsigned mode, const char **stage, int *site, int *status)
{
    if (mode==1 || mode==2) return matrix_transaction(mode);
    if (mode!=3 && mode!=4) return -1;
    *stage="precheck";
    int before=selector_mode();
    if (before<0) return before;
    if ((unsigned)before==mode) return 1;
    int uipc=fx30_cp_uipc_probe_runtime(cp);
    if (uipc!=FX30_CP_UIPC_READY) {
        *site=-1;
        *status=0;
        *stage=uipc==FX30_CP_UIPC_STOCK ? "uipc-stock" :
                uipc==FX30_CP_UIPC_HOOK_ONLY ? "uipc-hook-only" :
                uipc==FX30_CP_UIPC_HANDLER_ONLY ? "uipc-handler-only" :
                uipc==FX30_CP_UIPC_FOREIGN ? "uipc-foreign" : "uipc-read-error";
        return -9;
    }
    const unsigned char *next=mode==3 ? SEL_STOCK : SEL_A000;
    int ack=0;
    uint32_t cp_res=0;
    *site=-1;
    *stage="batch-patch";
    *status=send_selector_batch(next,&ack,&cp_res);
    int now=selector_mode();
    if (*status==PILOT_STATUS_OK && ack && now==(int)mode) {
        *stage="final-check";
        return 1;
    }
    if (*status==PILOT_STATUS_UNSUPPORTED && !ack) {
        *stage="uipc-osal";
        return -9;
    }
    *stage="final-check";
    if (now==before && !ack) return -7;
    if (now==before && ack && *status!=PILOT_STATUS_OK) return -7;
    return -8;
}

int raw_adc_change_report(unsigned mode, const char **stage, int *site, int *status)
{
    *stage="request"; *site=-1; *status=0;
    pthread_mutex_lock(&g_lock);
    int rc=change_locked(mode,stage,site,status);
    pthread_mutex_unlock(&g_lock);
    return rc;
}

__attribute__((visibility("default")))
int pilot_adc14_change(unsigned mode)
{
    const char *stage; int site,status;
    return raw_adc_change_report(mode,&stage,&site,&status);
}

__attribute__((visibility("default")))
int pilot_adc14_probe(void)
{
    unsigned char data[64];
    pthread_mutex_lock(&g_lock);
    int rc = read_stable(ADC_ADDR, data, 64);
    if (!rc) rc = decode(data);
    pthread_mutex_unlock(&g_lock);
    return rc;
}

PilotStatus raw_adc_init(const PilotApi *api)
{
    PilotStatus result=PILOT_STATUS_OK;
    if (!api || api->abi_version != PILOT_ABI_VERSION || api->struct_size < sizeof(*api))
        result=PILOT_STATUS_INVALID_ARGUMENT;
    else if (!(api->feature_flags & PILOT_FEATURE_CP_MEMORY) || !api->cp_mem ||
             api->cp_mem->struct_size < offsetof(PilotCpMemApi, write_async) ||
             !api->cp_mem->read || !api->cp_mem->patch)
        result=PILOT_STATUS_UNSUPPORTED;
    pthread_mutex_lock(&g_lock);
    cp = result==PILOT_STATUS_OK ? api->cp_mem : NULL;
    pthread_mutex_unlock(&g_lock);
    return result;
}
