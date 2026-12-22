/* RAMFX chunked service trigger: assemble pinned parts in RAM, validate, dlopen. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#include "chunk-manifest.h"

extern char *program_invocation_short_name;

#define TRIGGER_RESULT "/tmp_wbshd/ramfx-trigger-result.txt"
#define MODULE_RESULT "/tmp_wbshd/readcheck_result.txt"
#define ASSEMBLED "/tmp_wbshd/ramfx-assembled.so"

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long u64;

struct sha { u32 h[8]; u8 block[64]; u64 len; u32 fill; };
static const u32 K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};
static u32 ror32(u32 x, int n) { return (x >> n) | (x << (32 - n)); }
static void sha_block(struct sha *s, const u8 *p)
{
    u32 w[64], a, b, c, d, e, f, g, h;
    for (int i = 0; i < 16; i++)
        w[i] = (u32)p[4 * i] << 24 | (u32)p[4 * i + 1] << 16 | (u32)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++)
        w[i] = w[i - 16] + (ror32(w[i - 15], 7) ^ ror32(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 7] +
               (ror32(w[i - 2], 17) ^ ror32(w[i - 2], 19) ^ (w[i - 2] >> 10));
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3];
    e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (int i = 0; i < 64; i++) {
        u32 t1 = h + (ror32(e, 6) ^ ror32(e, 11) ^ ror32(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        u32 t2 = (ror32(a, 2) ^ ror32(a, 13) ^ ror32(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    for (int i = 0; i < 8; i++) {
        u32 v[8] = {a, b, c, d, e, f, g, h};
        s->h[i] += v[i];
    }
}
static void sha_init(struct sha *s)
{
    static const u32 iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                              0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(s->h, iv, sizeof(iv));
    s->len = 0;
    s->fill = 0;
}
static void sha_add(struct sha *s, const u8 *p, u64 n)
{
    s->len += n;
    while (n) {
        s->block[s->fill++] = *p++;
        n--;
        if (s->fill == 64) {
            sha_block(s, s->block);
            s->fill = 0;
        }
    }
}
static void sha_end(struct sha *s, u8 out[32])
{
    u64 bits = s->len * 8;
    u8 pad = 0x80;
    sha_add(s, &pad, 1);
    pad = 0;
    while (s->fill != 56)
        sha_add(s, &pad, 1);
    for (int i = 7; i >= 0; i--) {
        u8 b = (u8)(bits >> (8 * i));
        sha_add(s, &b, 1);
    }
    for (int i = 0; i < 8; i++) {
        out[4 * i] = (u8)(s->h[i] >> 24);
        out[4 * i + 1] = (u8)(s->h[i] >> 16);
        out[4 * i + 2] = (u8)(s->h[i] >> 8);
        out[4 * i + 3] = (u8)s->h[i];
    }
}
static void sha256(const void *p, size_t n, u8 out[32])
{
    struct sha s;
    sha_init(&s);
    sha_add(&s, p, n);
    sha_end(&s, out);
}

static void hex32(const u8 in[32], char out[65])
{
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[2 * i] = hex[in[i] >> 4];
        out[2 * i + 1] = hex[in[i] & 15];
    }
    out[64] = 0;
}

static void write_all(int fd, const char *p, size_t n)
{
    while (n) {
        ssize_t done = write(fd, p, n);
        if (done <= 0)
            return;
        p += done;
        n -= (size_t)done;
    }
}

static void report(const char *outcome, const char *reason, int module_result)
{
    char hex[65];
    char text[1200];
    hex32(chunk_whole_sha256, hex);
    int len = snprintf(text, sizeof(text),
        "ramfxchunk 1 for ILME-FX30 6.01\n"
        "euid %u\n"
        "pid %d\n"
        "process %s\n"
        "assembled %s\n"
        "bytes %u\n"
        "sha256 %s\n"
        "parts %u\n"
        "install %s\n"
        "reason %s\n"
        "module_result %s\n"
        "== done\n",
        (unsigned)geteuid(), (int)getpid(),
        program_invocation_short_name ? program_invocation_short_name : "unknown",
        ASSEMBLED, (unsigned)chunk_total_bytes, hex, (unsigned)chunk_part_count,
        outcome, reason, module_result ? "present" : "missing");
    if (len < 0)
        return;
    if ((size_t)len >= sizeof(text))
        len = (int)sizeof(text) - 1;
    int fd = open(TRIGGER_RESULT, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd >= 0) {
        write_all(fd, text, (size_t)len);
        close(fd);
    }
    fprintf(stderr, "FX30_RAMFX_CHUNK install=%s reason=%s module_result=%s\n",
            outcome, reason, module_result ? "present" : "missing");
}

static int read_exact(const char *path, u8 *out, size_t len)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    size_t pos = 0;
    while (pos < len) {
        ssize_t n = read(fd, out + pos, len - pos);
        if (n <= 0) {
            close(fd);
            return -1;
        }
        pos += (size_t)n;
    }
    u8 extra;
    ssize_t more = read(fd, &extra, 1);
    close(fd);
    return more == 0 ? 0 : -1;
}

static int write_new_file(const char *path, const u8 *data, size_t len)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0)
        return -1;
    size_t pos = 0;
    while (pos < len) {
        ssize_t n = write(fd, data + pos, len - pos);
        if (n <= 0) {
            close(fd);
            unlink(path);
            return -1;
        }
        pos += (size_t)n;
    }
    if (close(fd) != 0) {
        unlink(path);
        return -1;
    }
    return 0;
}

static const char *assemble(unsigned char **out)
{
    unsigned char *buf = malloc(chunk_total_bytes);
    if (!buf)
        return "alloc";
    size_t pos = 0;
    u8 digest[32];
    for (unsigned i = 0; i < chunk_part_count; i++) {
        const struct chunk_part *part = chunk_parts + i;
        if (read_exact(part->path, buf + pos, part->bytes) != 0) {
            memset(buf, 0, chunk_total_bytes);
            free(buf);
            return "part_read";
        }
        sha256(buf + pos, part->bytes, digest);
        if (memcmp(digest, part->sha256, 32) != 0) {
            memset(buf, 0, chunk_total_bytes);
            free(buf);
            return "part_sha256";
        }
        pos += part->bytes;
    }
    if (pos != chunk_total_bytes) {
        memset(buf, 0, chunk_total_bytes);
        free(buf);
        return "size";
    }
    sha256(buf, pos, digest);
    if (memcmp(digest, chunk_whole_sha256, 32) != 0) {
        memset(buf, 0, chunk_total_bytes);
        free(buf);
        return "whole_sha256";
    }
    if (pos < 4 || memcmp(buf, "\177" "ELF", 4) != 0) {
        memset(buf, 0, chunk_total_bytes);
        free(buf);
        return "not_elf";
    }
    if (write_new_file(ASSEMBLED, buf, pos) != 0) {
        memset(buf, 0, chunk_total_bytes);
        free(buf);
        return "assembled_write";
    }
    memset(buf, 0, chunk_total_bytes);
    *out = buf;
    return NULL;
}

__attribute__((constructor)) static void chunk_trigger_constructor(void)
{
    if (!program_invocation_short_name || strcmp(program_invocation_short_name, "im.elf") != 0) {
        report("REJECTED", "not_imelf", 0);
        return;
    }
    unsigned char *scratch = NULL;
    const char *why = assemble(&scratch);
    if (why) {
        report("TRIGGER_FAILED", why, 0);
        return;
    }
    free(scratch);
    void *handle
 = dlopen(ASSEMBLED, RTLD_LAZY | RTLD_LOCAL);
    if (!handle) {
        report("TRIGGER_FAILED", "dlopen", 0);
        unlink(ASSEMBLED);
        return;
    }
    dlclose(handle);
    int module_result = access(MODULE_RESULT, F_OK) == 0;
    unlink(ASSEMBLED);
    report("TRIGGER_OK", module_result ? "none" : "module_result_missing", module_result);
}
