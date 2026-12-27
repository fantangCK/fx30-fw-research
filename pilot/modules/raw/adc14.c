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
#include <pthread.h>
#include <string.h>
#include <stddef.h>
static const PilotCpMemApi *cp;
static const uint32_t ADC_ADDR = 0x220dc0u;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

/* selector immediates: two CP code sites choosing the table row */
static const uint32_t SEL_ADDR[2] = {0x457314u, 0x4aaa9cu};
static const unsigned char SEL_STOCK[8] = {0x4f,0xf4,0x21,0x45, 0x4f,0xf4,0x21,0x46};
static const unsigned char SEL_A000[8]  = {0x4f,0xf4,0x20,0x45, 0x4f,0xf4,0x20,0x46};

static const unsigned char guard[32] = {
    1,0xa0,0,0, 2,0xa0,0,0, 1,0xa1,0,0, 2,0xa1,0,0,
    0xf0,0xb5,3,0xaf,0x2d,0xe9,0,7,5,0x46,0x0c,0x46,0xe9,0x6d,0x8e,0x68
};
static const unsigned char suffix[20] = {
    8,0x68,0x31,0x88,0x6f,0xf2,0x8c,0xf4,0x40,0xf2,
    0x6e,0x18,0,0x28,0xe0,0x60,0xc0,0xf2,0xa3,0x28
};

/* byte layout matches cpapp-b-stock.bin offset 0x118dc0 (tail 70 47 00 bf). */
static int decode(const unsigned char *data)
{
    if (!data) return -2;
    if (data[0] != 0x70 || data[1] != 0x47 || data[2] != 0 || data[3] != 0xbf ||
        memcmp(data + 12, guard, sizeof guard) ||
        memcmp(data + 44, suffix, sizeof suffix)) return -3;
    for (unsigned i = 4; i <= 8; i += 4)
        if (data[i] || data[i + 2] || data[i + 3] ||
            (data[i + 1] != 0xa0 && data[i + 1] != 0xa1)) return -4;
    return (data[5] == 0xa1) * 2 + (data[9] == 0xa1);
}


/* stable read: two matching transfers of the whole line */
static int read_stable(uint32_t addr, unsigned char *out, unsigned len)
{
    unsigned char again[64];
    if (!cp || !cp->read || len > sizeof again) return -1;
    if (cp->read(addr, out, len) != PILOT_STATUS_OK) return -1;
    if (cp->read(addr, again, len) != PILOT_STATUS_OK) return -1;
    return memcmp(out, again, len) == 0 ? 0 : -1;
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

/* Check both selectors before either write. The normal RAW path owns only
 * selectors, never the experimental matrix. */
static int selector_mode(void)
{
    unsigned char line[8], table[64];
    if (read_stable(ADC_ADDR,table,64)) return -1;
    if (decode(table)!=1) return -2;
    for (unsigned i=0;i<2;i++)
        if (read_stable(SEL_ADDR[i],line+i*4,4)) return -1;
    if (!memcmp(line,SEL_STOCK,8)) return 3;
    if (!memcmp(line,SEL_A000,8)) return 4;
    return -2;
}

int raw_adc_live(void)
{
    pthread_mutex_lock(&g_lock);
    int mode=selector_mode();
    pthread_mutex_unlock(&g_lock);
    return mode;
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
    const unsigned char *old=before==3 ? SEL_STOCK : SEL_A000;
    const unsigned char *next=mode==3 ? SEL_STOCK : SEL_A000;
    unsigned char line[4];
    unsigned attempted=0;
    for (unsigned i=0;i<2;i++) {
        attempted=i+1;
        *site=(int)i;
        *stage="patch";
        *status=cp->patch(SEL_ADDR[i],old+i*4,next+i*4,4);
        if (*status!=PILOT_STATUS_OK) goto rollback;
        *stage="readback";
        *status=read_stable(SEL_ADDR[i],line,4);
        if (*status) goto rollback;
        *stage="mismatch";
        if (memcmp(line,next+i*4,4)) goto rollback;
    }
    *site=-1;
    *stage="final-check";
    if (selector_mode()==(int)mode) return 1;
rollback:
    while (attempted) {
        unsigned i=--attempted;
        if (read_stable(SEL_ADDR[i],line,4)) return -8;
        if (!memcmp(line,old+i*4,4)) continue;
        if (memcmp(line,next+i*4,4) ||
            cp->patch(SEL_ADDR[i],next+i*4,old+i*4,4)!=PILOT_STATUS_OK ||
            read_stable(SEL_ADDR[i],line,4) || memcmp(line,old+i*4,4)) return -8;
    }
    return selector_mode()==before ? -7 : -8;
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
    if (!api || api->abi_version != PILOT_ABI_VERSION || api->struct_size < sizeof(*api))
        return PILOT_STATUS_INVALID_ARGUMENT;
    if (!(api->feature_flags & PILOT_FEATURE_CP_MEMORY) || !api->cp_mem ||
        api->cp_mem->struct_size < offsetof(PilotCpMemApi, write_async) ||
        !api->cp_mem->read || !api->cp_mem->patch)
        return PILOT_STATUS_UNSUPPORTED;
    cp = api->cp_mem;
    return PILOT_STATUS_OK;
}
