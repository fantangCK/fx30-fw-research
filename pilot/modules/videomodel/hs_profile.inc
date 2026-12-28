/* FX30 6.01 av-cam.bin: six HS 50/59.94p profiles. Keep Sony quality
 * 26 (4:2:0 10-bit); never substitute the unrelated 100/120p ID 9.
 * No automatic writes at init, resume, mode change or menu refresh. */
static const uint32_t hs_keys[] = {102106,102107,101818,101819,101820,101821};
static const unsigned char hs_rates[2][24] = {
    {0,0,0,0,0x94,0xba,0x0a,0,6,0,0,0,0xc5,0x2d,0,0,4,0,0,0,0x6b,0xdc,2,0},
    {8,0,0,0,0xae,0x2f,0,0,8,0,0,0,0xa2,0x30,0,0,6,0,0,0,0x31,0x0a,3,0}
};
static size_t hs_offset(unsigned i) { return 0x4e8u + i*0x100u; }
static int hs_one(const unsigned char *page, unsigned i)
{
    const unsigned char *p = page + hs_offset(i);
    if (memcmp(p+0x20, hs_keys+i, 4)) return -1;
    for (int n=0; n<2; n++) if (!memcmp(p+0xac,hs_rates[n],24)) return n;
    return -1;
}
static int hs_classify(const unsigned char *page)
{
    int state = hs_one(page,0);
    for (unsigned i=1; i<REC_LEN(hs_keys); ++i)
        if (hs_one(page,i)!=state) return -1;
    return state;
}
static int hs_store(unsigned char *page,unsigned i,int from,int to)
{
    if (hs_one(page,i)!=from) return 0;
    memcpy(page+hs_offset(i)+0xac,hs_rates[to],24);
    __sync_synchronize();
    return hs_one(page,i)==to;
}
static int hs_commit(unsigned char *page,int to)
{
    int from=hs_classify(page);
    if (from<0 || (to!=0 && to!=1)) return -1;
    if (from==to) return to;
    unsigned i=0;
    for (; i<REC_LEN(hs_keys); ++i) if (!hs_store(page,i,from,to)) break;
    if (i==REC_LEN(hs_keys) && hs_classify(page)==to) return to;
    while (i) { --i; (void)hs_store(page,i,to,from); }
    return hs_classify(page)==from ? -2 : -3;
}
static int hs_context(const struct rec_state *s)
{
    return s->fmt==6 && s->region<2 && s->fps==s->region && s->quality==26;
}
static int hs_ready(void)
{
    struct rec_state s;
    return g_mode==VM_STOCK && rec_read(&s) && hs_context(&s) &&
           selectable(&bank_format,6) && selectable(&bank_fps_hs,s.fps) &&
           selectable(&bank_hs50,26);
}
static int hs_access(int target)
{
    static int failed;
    if (failed) return -3;
    /* Native inhibition alone is not a verified recording-idle signal.
     * Production stays probe-only until the FX30 idle cell is confirmed. */
#ifndef PILOT_HS_PROFILE_LAB
    if (target>=0) return -6;
#endif
    if (!hs_ready()) return -4;
    int fd=open("/dev/mem",target<0 ? O_RDONLY : O_RDWR);
    if (fd<0) return -5;
    unsigned char *page=mmap(NULL,4096,PROT_READ | (target<0 ? 0 : PROT_WRITE),
                             MAP_SHARED,fd,(off_t)(AVCAM_PHYS+0x3c8000u));
    close(fd);
    if (page==MAP_FAILED) return -5;
    int result=target<0 ? hs_classify(page) : hs_ready() ? hs_commit(page,target) : -4;
    munmap(page,4096);
    if (result==-3) failed=1;
    return result;
}
static void hs_select(PilotUiOption *opt,void *user)
{
    pthread_mutex_lock(&g_state_lock);
    int rc=hs_access((int)(intptr_t)user);
    const char *msg=rc==1 ? "200M profile" : rc==0 ? "45M stock" :
        rc==-6 ? "Lab only: idle guard pending" :
        rc==-4 ? "Set Standard, HS 50/60p 45M" : rc==-3 ? "Cold boot required" :
        rc==-2 ? "Failed, restored" : rc==-5 ? "Memory unavailable" : "Unknown profile";
    opt->action_text=rc<0 ? "Blocked" : msg;
    pthread_mutex_unlock(&g_state_lock);
    toast(msg);
}
static PilotUiOption hs_menu[] = {
    {.label="Check Active Profile",.kind=PILOT_UI_OPT_ACTION,.user=(void *)(intptr_t)-1,.action_text="Read",.on_change=hs_select},
    {.label="200M 4:2:0 10bit",.kind=PILOT_UI_OPT_ACTION,.user=(void *)(intptr_t)1,.action_text="Lab only",.on_change=hs_select},
    {.label="45M 4:2:0 10bit",.kind=PILOT_UI_OPT_ACTION,.action_text="Restore",.on_change=hs_select},
};
