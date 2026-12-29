/* FX30 6.01: read-only samples. No CP writes. The
 * table is authoritative; the observed allocation is an extra allowlist,
 * never a fallback when the table is missing or different. */
static PilotStatus (*meter_read)(uint64_t,void *,size_t);
typedef struct {
    uint8_t grid[44*30*8+128];
    int valid;
    char status[32];
} MeterSample;
static MeterSample snapshot;

static const char *meter_capture_into(MeterSample *dst)
{
    static const uint8_t get_map[]={0x03,0x28,0x12,0xd0,0x4e,0xf2,0x50,0x12,0xc0,0xeb,0xc0,0x00,0xc0,0xf2,0x1e,0x12};
    static const uint8_t layout[]={0xf0,0xb5,0x03,0xaf,0x2d,0xe9,0,0x0f,0x89,0xb0,0xd7,0xf8,0x08,0xc0,0x42,0xf0};
    uint8_t code[16];
    struct {uint64_t base;uint32_t size,count;} entry,end;
    _Static_assert(sizeof entry==16,"descriptor size");
    dst->valid=0;
    if(meter_read(0x7b3544,code,16)!=PILOT_STATUS_OK || memcmp(code,get_map,16) ||
       meter_read(0x7b101a,code,16)!=PILOT_STATUS_OK || memcmp(code,layout,16)) return "Check CP firmware";
    if(meter_read(0x11ee1a8,&entry,16)!=PILOT_STATUS_OK || entry.base!=0x81c2fb500ULL ||
       entry.size!=0x25800 || entry.count!=1) return "OPD map mismatch";
    /* Require two matching reads of bank zero. Never assemble a frame from
     * different samples if the producer is updating during DMA. */
    uint8_t confirm[4096];
    for(unsigned pass=0;pass<2;pass++) for(size_t off=0;off<sizeof dst->grid;off+=sizeof confirm) {
        size_t n=sizeof dst->grid-off;
        if(n>sizeof confirm) n=sizeof confirm;
        uint8_t *p=dst->grid+off;
        if(meter_read(entry.base+off,pass?confirm:p,n)!=PILOT_STATUS_OK) return "OPD read failed";
        if(pass && memcmp(p,confirm,n)) return "OPD busy; retry";
    }
    if(meter_read(0x11ee1a8,&end,16)!=PILOT_STATUS_OK || memcmp(&entry,&end,16)) return "OPD map changed";
    /* The bytes after 44x30 are a producer trailer and vary after reboot.
     * Do not use the old trailer markers as a layout gate. The bounded
     * 44x30 payload and CP table identity are the authoritative checks. */
    unsigned sum=0;
    for(size_t i=0;i<44*30*8;i+=2) {
        int v=(int16_t)meter_word(dst->grid+i);
        /* Match upstream Canvas: signed status/black words are not fatal;
         * only the linear 12-bit interval contributes to the sample. */
        if(v>=0 && v<=4095) sum+=(unsigned)v;
    }
    dst->valid=1;
    snprintf(dst->status,sizeof dst->status,"44x30 Avg %u",sum/(44*30*4));
    return dst->status;
}

static int meter_render_locked(uint16_t *panel)
{
    PilotMeterScope s;
    int ok=snapshot.valid && opd.mode!=OPD_OFF &&
        pilot_meter_scope(snapshot.grid,44*30*8,44,30,opd.curve,&s);
    if(ok) opd_panel(&s,opd.mode,panel);
    return ok;
}

/* Render the last validated sample on demand. This is not a live frame. */
int pilot_monitor_copy_snapshot_v1(uint16_t *panel,size_t capacity)
{
    if(!panel || capacity<PILOT_OPD_PIXELS*sizeof *panel || (uintptr_t)panel%_Alignof(uint16_t)) return 0;
    if(pthread_mutex_trylock(&opd_lock)) return 0;
    int ok=meter_render_locked(panel);
    pthread_mutex_unlock(&opd_lock);
    return ok;
}
