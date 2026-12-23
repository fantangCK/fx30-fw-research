/* Read-only snapshots, not instruction tracing. A sample is sequential and
 * the middle one starts only AFTER the first seven-field Shadow match. */
struct selector_sample { unsigned init, gate, extra, valid; };
static int selector_guard(void *ctx, adc14_stable_reader read_line)
{
    static const struct { unsigned base, offset, len; unsigned char bytes[34]; } sites[]={
        {0x4571c0,56,16,{0x4d,0xf2,0x20,0x60,0x0e,0x46,0xc0,0xf2,0x55,0x10,0xb0,0xf8,0x86,0x50,0x2d,0xb1}},
        {0x4572c0,46,34,{0x4d,0xf2,0xbc,0x36,0x41,0xf2,0x14,0x60,0xd4,0xe9,0x0e,0x21,0xd4,0xf8,0x10,0x32,0xc0,0xf2,0x55,0x16,0x20,0x58,0x76,0x68,0x00,0x90,0x06,0xf0,0x01,0x00,0x32,0xf2,0xe1,0xf6}},
        {0x4aaa40,50,34,{0xb6,0xf5,0x20,0x4f,0x31,0xd1,0x4d,0xf2,0xbc,0x30,0xda,0xe9,0x3c,0x12,0xda,0xf8,0x34,0x31,0x00,0x94,0xc0,0xf2,0x55,0x10,0x40,0x68,0x00,0xf0,0x01,0x00,0xdf,0xf1,0x1f,0xf3}},
        {0xa8a0c0,28,14,{0x4e,0xf2,0x12,0x40,0xc0,0xf2,0x5c,0x10,0x90,0xf8,0xe0,0x00,0x01,0x28}}
    };
    unsigned char buf[128];
    for (unsigned i=0;i<sizeof sites/sizeof sites[0];++i) {
        if (read_line(ctx,sites[i].base,buf,sizeof buf)!=1) return -2;
        if (memcmp(buf+sites[i].offset,sites[i].bytes,sites[i].len)) return -3;
    }
    return 1;
}
static void selector_read(struct selector_sample *s,void *ctx,adc14_stable_reader read_line)
{
    unsigned char buf[64];
    *s=(struct selector_sample){0};
    if (read_line(ctx,0x155d3c0,buf,64)==1) { s->gate=buf[0]&1; s->valid|=1; }
    if (read_line(ctx,0x155d680,buf,64)==1) { s->init=buf[38]|((unsigned)buf[39]<<8); s->valid|=2; }
    if (read_line(ctx,0x15ce4c0,buf,64)==1) { s->extra=buf[50]; s->valid|=4; }
}
static void selector_labels(const struct selector_sample s[3],char labels[4][32])
{
    char values[3][10];
    for(unsigned i=0;i<3;++i) {
        char *p=values[i];
        strcpy(p,"----/-/--");
        if (s[i].valid&2) { snprintf(p,5,"%04X",s[i].init&65535); p[4]='/'; }
        if (s[i].valid&1) p[5]='0'+s[i].gate;
        if (s[i].valid&4) snprintf(p+7,3,"%02X",s[i].extra&255);
    }
    snprintf(labels[1],32,"Pre %.9s Post %.9s",values[0],values[2]);
    snprintf(labels[2],32,"Near %s",values[1]);
}

