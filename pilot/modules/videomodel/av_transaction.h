#pragma once
#ifndef AV_STORE
static size_t av_store(void *dst,const void *src,size_t n)
{
    memcpy(dst,src,n);
    return n;
}
#define AV_STORE av_store
#endif
/* All offsets are relative to the file, not to the start of the mapping. */
static int av_transaction_checked(uint8_t *map,uint32_t base,size_t span,
                          const struct vm_patch *sites,size_t count,
                          const struct vm_patch *guards,size_t ng,int apply,int *already,int probe)
{
    int stock=1,patched=1;
    *already=0;
    for(size_t i=0;i<ng+count;i++) {
        const struct vm_patch *p=i<ng ? guards+i : sites+(i-ng);
        if (!p->len || p->addr<base || p->len>span || p->addr-base>span-p->len) return -44;
        const uint8_t *cur=map+(p->addr-base);
        int match=!memcmp(cur,p->stock,p->len);
        if (i<ng) {
            if (!match) return -44;
        } else {
            stock &= match;
            patched &= !memcmp(cur,p->patch,p->len);
        }
    }
    if (apply ? patched : stock) { *already=1; return 0; }
    if (!(apply ? stock : patched)) return -42;
    if (probe) return 0;
    for(size_t i=0;i<count;i++) {
        const struct vm_patch *p=sites+i;
        uint8_t *cur=map+(p->addr-base);
        const uint8_t *to=apply ? p->patch : p->stock;
        const uint8_t *from=apply ? p->stock : p->patch;
        int drift=memcmp(cur,from,p->len)!=0;
        size_t put=drift ? 0 : AV_STORE(cur,to,p->len);
        __sync_synchronize();
        if (put==p->len && !memcmp(cur,to,p->len)) continue;
        /* Only a backend-reported prefix belongs to us. Never infer ownership
         * from a mixture of old/new bytes after a full mapped store. */
        int rc=drift ? -45 : -43;
        for(size_t j=i+!drift;j>0;j--) {
            p=sites+j-1;
            cur=map+(p->addr-base);
            from=apply ? p->stock : p->patch;
            to=apply ? p->patch : p->stock;
            size_t n=j==i+1 ? put : p->len;
            if (!memcmp(cur,from,p->len)) continue;
            if (n>p->len || memcmp(cur,to,n) || memcmp(cur+n,from+n,p->len-n)) {
                rc=-45;
                continue;
            }
            size_t restored=AV_STORE(cur,from,n);
            __sync_synchronize();
            if (restored!=n || memcmp(cur,from,p->len)) rc=-45;
        }
        return rc;
    }
    return 1;
}
static inline int av_transaction(uint8_t *map,uint32_t base,size_t span,
                          const struct vm_patch *sites,size_t count,
                          const struct vm_patch *guards,size_t ng,int apply,int *already)
{
    return av_transaction_checked(map,base,span,sites,count,guards,ng,apply,already,0);
}
