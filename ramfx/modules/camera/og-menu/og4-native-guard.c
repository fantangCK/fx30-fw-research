/* R7 recording guard. Restrict native setters and hide PAL 100p while OG owns recording. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef unsigned (*get_fn)(void);
typedef void (*set_fn)(unsigned);

struct parent_def {
    unsigned parent,pid,get,set,block;
    set_fn replacement;
    set_fn *original;
    uintptr_t saved;
    int active;
    const char *name;
};

static uintptr_t appfw;
static int armed;
static set_fn original_format_set,original_s4k_rate_set,original_hs4k_rate_set,original_hs50_quality_set;

static void hook_format_set(unsigned value);
static void hook_s4k_rate_set(unsigned value);
static void hook_hs4k_rate_set(unsigned value);
static void hook_hs50_quality_set(unsigned value);

static struct parent_def hooks[] = {
    /* record-setup.c's verified parent anchors.  The slot at +0x80 normally
       holds appFw's setter and is what native menu/FN paths call through. */
    {0x43afa88,0x399,0x1de69f4,0x1e34a58,0x1e2f748,hook_format_set,&original_format_set,0,0,"format"},
    {0x43dd5a8,0x39c,0x1de727c,0x1e498ec,0x1e2f4a8,hook_hs4k_rate_set,&original_hs4k_rate_set,0,0,"HS4K rate"},
    {0x43d7398,0x39d,0x1de72f4,0x1e49870,0x1e2f2b0,hook_s4k_rate_set,&original_s4k_rate_set,0,0,"S4K rate"},
    {0x43f6b30,0x3a4,0x1de763c,0x1e4a6d0,0x1e2e8a0,hook_hs50_quality_set,&original_hs50_quality_set,0,0,"HS50 quality"},
};

static unsigned read32(uintptr_t address)
{
    unsigned value;
    memcpy(&value,(const void *)address,sizeof(value));
    return value;
}
static uintptr_t readptr(uintptr_t address)
{
    uintptr_t value;
    memcpy(&value,(const void *)address,sizeof(value));
    return value;
}
static int writeptr(uintptr_t address,uintptr_t value)
{
    int fd=open("/proc/self/mem",O_RDWR);
    if(fd<0)return -1;
    ssize_t written=pwrite(fd,&value,sizeof(value),(off_t)address);
    close(fd);
    if(written!=(ssize_t)sizeof(value))return -2;
    __sync_synchronize();
    return readptr(address)==value?0:-3;
}
static unsigned format_value(void)
{
    return appfw?((get_fn)(appfw+0x1de69f4))():~0u;
}
static void reject(const char *name,unsigned value)
{
    fprintf(stderr,"FX30_RAMFX_OG_GUARD reject %s=%u\n",name,value);
}

static void hook_format_set(unsigned value)
{
    if(armed && value!=format_value()){
        reject("format",value);
        return;
    }
    original_format_set(value);
}
extern int ramfx_og57_selected(void);
static int rate_allowed(unsigned value)
{
    /* PAL OG profiles currently implemented by this build: 50p and 25p.
       The 5.7K state covers 25p only. */
    if(ramfx_og57_selected())return value==3;
    return value==1 || value==3;
}
static void hook_s4k_rate_set(unsigned value)
{
    if(armed && !rate_allowed(value)){
        reject("S4K rate",value);
        return;
    }
    original_s4k_rate_set(value);
}
static void hook_hs4k_rate_set(unsigned value)
{
    if(armed && value!=1){
        reject("HS4K rate",value);
        return;
    }
    original_hs4k_rate_set(value);
}
static int hs50_quality_allowed(unsigned value)
{
    /* HEVC 4:2:2 50p has a documented record-start restart.  Only the
       evidenced 4:2:0 values are allowed while OG is active. */
    return value==12 || value==21 || value==26;
}
static void hook_hs50_quality_set(unsigned value)
{
    if(armed && !hs50_quality_allowed(value)){
        reject("HS50 quality",value);
        return;
    }
    original_hs50_quality_set(value);
}

static int parent_valid(const struct parent_def *hook)
{
    uintptr_t parent=appfw+hook->parent;
    return read32(parent+0x64)==hook->pid &&
           readptr(parent+0x78)==appfw+hook->get &&
           readptr(parent+0x80)==appfw+hook->set &&
           readptr(parent+0xa8)==appfw+hook->block;
}

extern uintptr_t ramfx_record_100p_show_slot(uintptr_t base, unsigned format_id);
static struct rate_visibility {
    uintptr_t slot, original;
} visibility[2];

static unsigned hide_100p(void) { return 0; }

static int restore_visibility(void)
{
    int failed = 0;
    for (unsigned i = 0; i < 2; ++i) {
        struct rate_visibility *item = &visibility[i];
        if (!item->slot) continue;
        uintptr_t current = readptr(item->slot);
        if (current != item->original &&
            (current != (uintptr_t)hide_100p || writeptr(item->slot, item->original))) {
            failed = 1;
            continue;
        }
        item->slot = 0;
    }
    return failed;
}

int ramfx_og4_guard_matches(uintptr_t base, unsigned parent, uintptr_t stock, uintptr_t current)
{
    if (!armed || base != appfw) return 0;
    for (unsigned i=0; i<sizeof(hooks)/sizeof(hooks[0]); ++i) {
        const struct parent_def *h=hooks+i;
        if (h->parent == parent)
            return h->active && h->saved == stock && current == (uintptr_t)h->replacement;
    }
    return 0;
}

int ramfx_og4_guard_active(void)
{
    return armed;
}

int ramfx_og4_guard_apply(uintptr_t base)
{
    if(armed)return -1;
    if(!base)return -1;
    appfw=base;
    for(unsigned i=0;i<sizeof(hooks)/sizeof(hooks[0]);i++){
        struct parent_def *hook=hooks+i;
        uintptr_t slot=appfw+hook->parent+0x80;
        if(!parent_valid(hook)){
            fprintf(stderr,"FX30_RAMFX_OG_GUARD preimage failed %s\n",hook->name);
            goto fail;
        }
        hook->saved=readptr(slot);
        *hook->original=(set_fn)hook->saved;
        hook->active=1;
        int rc=writeptr(slot,(uintptr_t)hook->replacement);
        if(rc){
            fprintf(stderr,"FX30_RAMFX_OG_GUARD write failed %s rc=%d\n",hook->name,rc);
            goto fail;
        }
    }
    for (unsigned i = 0; i < 2; ++i) {
        uintptr_t slot = ramfx_record_100p_show_slot(base, 6 + i);
        if (!slot) goto fail;
        visibility[i] = (struct rate_visibility){slot, readptr(slot)};
        if (writeptr(slot, (uintptr_t)hide_100p)) goto fail;
    }
    armed=1;
    fprintf(stderr,"FX30_RAMFX_OG_GUARD active\n");
    return 0;
fail:;
    int restore_failed=restore_visibility();
    for(unsigned i=sizeof(hooks)/sizeof(hooks[0]);i-- >0;){
        struct parent_def *hook=hooks+i;
        if(!hook->active)continue;
        if(writeptr(appfw+hook->parent+0x80,hook->saved))restore_failed=1;
        else hook->active=0;
    }
    if(restore_failed)armed=1;
    return -2;
}

int ramfx_og4_guard_restore(void)
{
    if(!armed && !appfw)return 0;
    int failed=restore_visibility();
    for(unsigned i=sizeof(hooks)/sizeof(hooks[0]);i-- >0;){
        struct parent_def *hook=hooks+i;
        if(!hook->active)continue;
        if(writeptr(appfw+hook->parent+0x80,hook->saved))failed=1;
        else hook->active=0;
    }
    if(failed)return -1;
    armed=0;
    fprintf(stderr,"FX30_RAMFX_OG_GUARD restored\n");
    return 0;
}
