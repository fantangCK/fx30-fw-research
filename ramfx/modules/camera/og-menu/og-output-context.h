#ifndef RAMFX_OG_OUTPUT_CONTEXT_H
#define RAMFX_OG_OUTPUT_CONTEXT_H
#include <stdint.h>
typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned char u8;
enum { PAGE = 4096, LIMIT = 64, OPENAT = 56, CLOSE = 57, WRITE = 64,
       GETEUID = 175, MUNMAP = 215, MMAP = 222 };
struct dma { u64 phys; volatile u8 *buf; };
typedef u32 (*dma_fn)(u32, u64, u64, u32);
extern dma_fn transfer;
void barrier(void);
extern char *l16_detail;
int l16_run(struct dma *d,int op);
int l57_run(struct dma *d,int op);
#endif
