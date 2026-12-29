#include "../video-rates.h"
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
static set_fn original_format_set,original_s4k_rate_set,original_hs4k_rate_set,original_hs50_quality_set,original_hs24_quality_set;

static void hook_format_set(unsigned value);
static void hook_s4k_rate_set(unsigned value);
static void hook_hs4k_rate_set(unsigned value);
static void hook_hs50_quality_set(unsigned value);
static void hook_hs24_quality_set(unsigned value);

#if RAMFX_OG4_HS422_LAB
#include "og4-hs50.h"
static set_fn original_proxy_set;
static void hook_proxy_set(unsigned value)
{
    /* Off is 1. Do not change or persist Proxy on the user's behalf. */
    if (value==1) original_proxy_set(value);
}
#endif
static struct parent_def hooks[] = {
#if RAMFX_OG4_HS422_LAB
    {0x43e6078,0x3f3,0x1de976c,0x1e3505c,0x1e29bdc,hook_proxy_set,&original_proxy_set,0,0,"Proxy"},
#endif
    /* record-setup.c's verified parent anchors.  The slot at +0x80 normally
       holds appFw's setter and is what native menu/FN paths call through. */
    {0x43afa88,0x399,0x1de69f4,0x1e34a58,0x1e2f748,hook_format_set,&original_format_set,0,0,"format"},
    {0x43dd5a8,0x39c,0x1de727c,0x1e498ec,0x1e2f4a8,hook_hs4k_rate_set,&original_hs4k_rate_set,0,0,"HS4K rate"},
    {0x43d7398,0x39d,0x1de72f4,0x1e49870,0x1e2f2b0,hook_s4k_rate_set,&original_s4k_rate_set,0,0,"S4K rate"},
    {0x43f6b30,0x3a4,0x1de763c,0x1e4a6d0,0x1e2e8a0,hook_hs50_quality_set,&original_hs50_quality_set,0,0,"HS50 quality"},
    {0x43ece98,0x3a5,0x1de76b4,0x1e4a654,0x1e2e718,hook_hs24_quality_set,&original_hs24_quality_set,0,0,"HS24 quality"},
};

/* Per-row inhibition override for the native HS quality lists.  Outside the scoped HS50 lab, the 4:2:2
   rows reboot the encoder at the 2560 open-gate height, so while OG owns
   recording the native menu must not offer them at all: each row's +0x78
   availability callback is pointed at inhibit_always() and restored with
   the guard.  quality.c's audited row anchors (value/pid/callback) are the
   pre-image; a mismatch leaves the stock row untouched. */
static unsigned inhibit_always(void) { return 1; }

struct row_def {
    unsigned rows,slot,value,pid,inhibit;
    uintptr_t saved;
    int active;
    const char *name;
};

static struct row_def row_hooks[] = {
    {0x43edb40,0,16,0x3a5,0x1e2e868,0,0,"HS24 100M 4:2:2"},
    {0x43edb40,2,23,0x3a5,0x1e2e7f8,0,0,"HS24 50M 4:2:2"},
    {0x43f7468,0,8,0x3a4,0x1e2e9f0,0,0,"HS50 200M 4:2:2"},
    {0x43f7468,2,16,0x3a4,0x1e2e980,0,0,"HS50 100M 4:2:2"},
};

/* Frame-rate row inhibition: rows of both native frame-rate tables that the
   active OG mode cannot record are greyed out in the native menu instead of
   merely being rejected at the setter.  The whitelist is exactly
   ramfx_og_rate_ok(region, value, is57), so the rows that stay selectable
   always match what the hooks pass; format-specific restrictions fall out of
   which rows exist in each table (e.g. HS has no 25p/29.97p rows natively).
   Static preimages audited against stock appFw 72d9136f: row value at +0x40,
   pid at +0x44, availability callback at +0x78, stride 0x98. */
struct rate_row_pre { unsigned value, inhibit; };
static const struct rate_row_pre hs_rate_rows[] = {
    {0,0x1e2f5f8},{1,0x1e2f5c0},{4,0x1e2f588},{5,0x1e2f550},{6,0x1e2f518},{8,0x1e2f4e0},
};
static const struct rate_row_pre s_rate_rows[] = {
    {0,0x1e2f470},{1,0x1e2f438},{2,0x1e2f400},{3,0x1e2f3c8},
    {4,0x1e2f390},{5,0x1e2f358},{6,0x1e2f320},{8,0x1e2f2e8},
};
#define RATE_ROW_MAX 8
static const struct rate_table_def {
    unsigned parent, rows, count, pid;
    const struct rate_row_pre *pre;
    const char *name;
} rate_tables[] = {
    {0x43dd5a8,0x43df420,6,0x39c,hs_rate_rows,"HS4K rate rows"},
    {0x43d7398,0x43db120,8,0x39d,s_rate_rows,"S4K rate rows"},
};
static struct rate_row_state {
    uintptr_t slot, saved;
    int active;
} rate_row_state[2][RATE_ROW_MAX];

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
static unsigned curget(unsigned off);
static unsigned curget(unsigned off)
{
    return appfw?((get_fn)(appfw+off))():~0u;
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
extern int ramfx_og_region(void);
static int rate_allowed(unsigned value)
{
    return ramfx_og_rate_ok(ramfx_og_region(), value, ramfx_og57_selected());
}
static void hook_s4k_rate_set(unsigned value)
{
    if(armed && value!=curget(0x1de72f4) && !rate_allowed(value)){
        reject("S4K rate",value);
        return;
    }
    original_s4k_rate_set(value);
}
static void hook_hs4k_rate_set(unsigned value)
{
    /* Mirror the profile gate instead of the stale 50p-only hardcode, and
       always let same-value rewrites through: mode transitions re-apply the
       live rate through this setter and dropping them desyncs decl/current. */
#if RAMFX_OG4_HS422_LAB
    if(armed && ramfx_og50_ordered() && value!=1){reject("HS50 rate",value);return;}
#endif
    if(armed && value!=curget(0x1de727c) && !rate_allowed(value)){
        reject("HS4K rate",value);
        return;
    }
    original_hs4k_rate_set(value);
}
static int hs50_quality_allowed(unsigned value)
{
#if RAMFX_OG4_HS422_LAB
    if(ramfx_og50_ordered())return og50_quality_ok(value) && ramfx_og50_live();
#endif
    /* HEVC 4:2:2 50p has a documented record-start restart.  Only the
       evidenced 4:2:0 values are allowed while OG is active. */
    return value==12 || value==21 || value==26;
}
static void hook_hs50_quality_set(unsigned value)
{
    /* 5.7K keeps the native HS quality path: no 4:2:0 restriction.
       Same-value rewrites (mode-transition sync) always pass. */
    if(armed && !ramfx_og57_selected() && value!=curget(0x1de763c) &&
       !hs50_quality_allowed(value)){
        reject("HS50 quality",value);
        return;
    }
#if RAMFX_OG4_HS422_LAB
    if(armed && ramfx_og50_ordered() && value!=curget(0x1de763c)){
        if(!ramfx_og50_change(appfw,value))reject("HS50 readback",value);
        return;
    }
#endif
    original_hs50_quality_set(value);
}
static int hs24_quality_allowed(unsigned value)
{
    /* Same 4:2:0-only rule for the 23.98p list: 100M/50M/30M 4:2:0 10-bit. */
    return value==17 || value==24 || value==27;
}
static void hook_hs24_quality_set(unsigned value)
{
    if(armed && !ramfx_og57_selected() && value!=curget(0x1de76b4) &&
       !hs24_quality_allowed(value)){
        reject("HS24 quality",value);
        return;
    }
    original_hs24_quality_set(value);
}

static int row_valid(const struct row_def *hook)
{
    uintptr_t row=appfw+hook->rows+(uintptr_t)hook->slot*0x98;
    return read32(row+0x40)==hook->value && read32(row+0x44)==hook->pid &&
           readptr(row+0x78)==appfw+hook->inhibit &&
           *(const unsigned char *)(row+0x22);
}

static int apply_rows(void)
{
    /* 5.7K keeps the native HS quality path: 4:2:2 rows stay untouched. */
    if(ramfx_og57_selected())return 0;
    for(unsigned i=0;i<sizeof(row_hooks)/sizeof(row_hooks[0]);i++){
        struct row_def *hook=row_hooks+i;
        uintptr_t slot=appfw+hook->rows+(uintptr_t)hook->slot*0x98+0x78;
        if(!row_valid(hook)){
            fprintf(stderr,"FX30_RAMFX_OG_GUARD row preimage failed %s\n",hook->name);
            return -1;
        }
#if RAMFX_OG4_HS422_LAB
        /* Retain Sony's own availability callbacks, never force-enable a row. */
        if(hook->pid==0x3a4 && ramfx_og50_ordered())continue;
#endif
        hook->saved=readptr(slot);
        hook->active=1;
        if(writeptr(slot,(uintptr_t)inhibit_always)){
            fprintf(stderr,"FX30_RAMFX_OG_GUARD row write failed %s\n",hook->name);
            return -2;
        }
    }
    return 0;
}

static int restore_inhibit(uintptr_t slot,uintptr_t saved)
{
#if RAMFX_OG4_HS422_LAB
    uintptr_t current=readptr(slot);
    if(current==saved)return 0;
    if(current!=(uintptr_t)inhibit_always)return -1;
#endif
    return writeptr(slot,saved);
}

static int restore_rows(void)
{
    int failed=0;
    for(unsigned i=sizeof(row_hooks)/sizeof(row_hooks[0]);i-- >0;){
        struct row_def *hook=row_hooks+i;
        if(!hook->active)continue;
        if(restore_inhibit(appfw+hook->rows+(uintptr_t)hook->slot*0x98+0x78,hook->saved))failed=1;
        else hook->active=0;
    }
    return failed;
}

static int rate_row_valid(const struct rate_table_def *table, unsigned i)
{
    uintptr_t row=appfw+table->rows+(uintptr_t)i*0x98;
    return read32(row+0x40)==table->pre[i].value &&
           read32(row+0x44)==table->pid &&
           readptr(row+0x78)==appfw+table->pre[i].inhibit;
}

static int apply_rate_rows(void)
{
    unsigned region=(unsigned)ramfx_og_region();
    int is57=ramfx_og57_selected();
    for(unsigned t=0;t<sizeof(rate_tables)/sizeof(rate_tables[0]);t++){
        const struct rate_table_def *table=rate_tables+t;
        uintptr_t parent=appfw+table->parent;
        if(read32(parent+0x54)!=table->count ||
           readptr(parent+0x58)!=appfw+table->rows){
            fprintf(stderr,"FX30_RAMFX_OG_GUARD rate table preimage failed %s\n",table->name);
            return -1;
        }
        for(unsigned i=0;i<table->count;i++){
            if(!rate_row_valid(table,i)){
                fprintf(stderr,"FX30_RAMFX_OG_GUARD rate row preimage failed %s row%u\n",table->name,i);
                return -1;
            }
#if RAMFX_OG4_HS422_LAB
            if(t==0 && ramfx_og50_ordered()){
                if(table->pre[i].value==1)continue;
            }else
#endif
            if(ramfx_og_rate_ok(region,table->pre[i].value,is57))continue;
            uintptr_t slot=appfw+table->rows+(uintptr_t)i*0x98+0x78;
            rate_row_state[t][i].saved=readptr(slot);
            rate_row_state[t][i].slot=slot;
            rate_row_state[t][i].active=1;
            if(writeptr(slot,(uintptr_t)inhibit_always)){
                fprintf(stderr,"FX30_RAMFX_OG_GUARD rate row write failed %s row%u\n",table->name,i);
                return -2;
            }
        }
    }
    return 0;
}

static int restore_rate_rows(void)
{
    int failed=0;
    for(unsigned t=2;t-- >0;){
        for(unsigned i=RATE_ROW_MAX;i-- >0;){
            struct rate_row_state *state=rate_row_state[t]+i;
            if(!state->active)continue;
            if(restore_inhibit(state->slot,state->saved))failed=1;
            else state->active=0;
        }
    }
    return failed;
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

#if RAMFX_OG4_HS422_LAB
int ramfx_og50_guard_intact(uintptr_t base)
{
    if(!armed || base!=appfw)return 0;
    for(unsigned i=0;i<sizeof hooks/sizeof *hooks;i++){
        const struct parent_def *h=hooks+i;
        if(!ramfx_og4_guard_matches(base,h->parent,base+h->set,readptr(base+h->parent+0x80)))return 0;
    }
    return 1;
}
#endif

int ramfx_og4_guard_active(void)
{
    return armed;
}

static int restore_parent(struct parent_def *hook)
{
    uintptr_t slot=appfw+hook->parent+0x80;
#if RAMFX_OG4_HS422_LAB
    uintptr_t current=readptr(slot);
    if(current==hook->saved)return 0;
    if(current!=(uintptr_t)hook->replacement)return -1;
#endif
    return writeptr(slot,hook->saved);
}

int ramfx_og4_guard_apply(uintptr_t base)
{
    if(armed)return -1;
    if(!base)return -1;
    appfw=base;
    for(unsigned i=0;i<sizeof(hooks)/sizeof(hooks[0]);i++){
        struct parent_def *hook=hooks+i;
#if RAMFX_OG4_HS422_LAB
        if(hook->replacement==hook_proxy_set && !ramfx_og50_ordered())continue;
#endif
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
    if (apply_rows()) goto fail;
    if (apply_rate_rows()) goto fail;
    armed=1;
    fprintf(stderr,"FX30_RAMFX_OG_GUARD active\n");
    return 0;
fail:;
    int restore_failed=restore_rows();
    if(restore_rate_rows())restore_failed=1;
    if(restore_visibility())restore_failed=1;
    for(unsigned i=sizeof(hooks)/sizeof(hooks[0]);i-- >0;){
        struct parent_def *hook=hooks+i;
        if(!hook->active)continue;
        if(restore_parent(hook))restore_failed=1;
        else hook->active=0;
    }
    if(restore_failed)armed=1;
    return -2;
}

int ramfx_og4_guard_restore(void)
{
    if(!armed && !appfw)return 0;
    int failed=restore_rows();
    if(restore_rate_rows())failed=1;
    if(restore_visibility())failed=1;
    for(unsigned i=sizeof(hooks)/sizeof(hooks[0]);i-- >0;){
        struct parent_def *hook=hooks+i;
        if(!hook->active)continue;
        if(restore_parent(hook))failed=1;
        else hook->active=0;
    }
    if(failed)return -1;
    armed=0;
    fprintf(stderr,"FX30_RAMFX_OG_GUARD restored\n");
    return 0;
}
