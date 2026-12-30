/* The real live worker with simulated AP, CP, time and LCD callbacks. */
static unsigned ticks,writes,requests,scenario,seen;
static int menu_open(void) { return scenario==18 || (scenario==19 && requests); }
static unsigned frames(void) { return ticks; }
static void advance(int ms)
{
    fake_time+=ms;
    if(scenario!=1) ++ticks;
    if(pending && requests && scenario!=2) {
        assert(pending==1);
        if(requests==1 && raw[0]==61) ++seen;
        pending=0;
    }
    if(requests==1 && scenario==14) bad_field=0x822ad98; /* movie */
    if(requests==1 && scenario==15) bad_field=0x82205e4; /* menu */
    if(requests==1 && scenario==16) bad_field=0x83219fc; /* brightness */
    if(requests==1 && scenario==13 && writes==3) fake_time+=800;
    if(requests==1 && scenario==3) hdmi=1;
    if(requests==1 && scenario==4) atomic_store(&live_cancel,1);
    if(scenario==5 && ticks==2) fake_time+=15000;
}
static PilotStatus compare_patch(uint64_t addr,const void *before,const void *after,size_t n)
{
    assert(n==4 && (addr==LIVE_MATRIX || addr==LIVE_PENDING));
    void *where=addr==LIVE_MATRIX?(void *)raw:(void *)&pending;
    assert(!memcmp(where,before,n));
    ++writes;
    if(addr==LIVE_PENDING) {
        assert(!pending && *(const uint32_t *)after==1);
        ++requests;
        assert(raw[0]==(requests==1 && scenario!=9?61:0));
    }
    if(scenario==6 && writes==1) return PILOT_STATUS_CONFLICT;
    if(scenario==7 && writes==3) return PILOT_STATUS_IO;
    memcpy(where,after,n);
    if(scenario==8 && writes==1) raw[0]=40;
    if(scenario==9 && writes==1) return PILOT_STATUS_IO;
    if(scenario==10 && writes==2) return PILOT_STATUS_IO;
    if(scenario==11 && writes==1) hdmi=1;
    if(scenario==17 && writes==2) { pending=0; return PILOT_STATUS_IO; } /* lost ack */
    if(scenario==12 && writes==4) return PILOT_STATUS_IO;
    return PILOT_STATUS_OK;
}
static void test_live(Calibration base)
{
    cp_patch=compare_patch;
    drop=0;
    LiveJob j={.base=BASE,.frames=frames,.menu=menu_open,.original=base,.params={[RED]=6}};
    uint8_t copy[sizeof raw]; memcpy(copy,raw,sizeof raw);
    for(scenario=0;scenario<=19;scenario++) {
        memcpy(raw,copy,sizeof raw); atomic_store(&live_cancel,0);
        bad_field=writes=requests=seen=hdmi=pending=ticks=fake_time=0;
        int result=live_run(&j);
        if(!scenario) assert(result==LV_DONE && writes==4 && requests==2 && seen==1 && !pending);
        else if(scenario==1 || scenario==5 || scenario==18) assert(result==LV_NO_VIEW && !writes);
        else if(scenario==4 || scenario==15 || scenario==19) assert(result==LV_STOPPED && writes==4 && requests==2);
        else if(scenario==6) assert(result==LV_REJECT && writes==1);
        else if(scenario==8) assert(result==LV_LOCKED && writes==1 && raw[0]==40);
        else if(scenario==7) assert(result==LV_LOCKED && writes==3 && raw[0]==61);
        else if(scenario==14 || scenario==16) assert(result==LV_LOCKED && writes==3);
        else if(scenario==17) assert(result==LV_LOCKED && writes==4 && requests==2);
        else if(scenario==11) assert(result==LV_LOCKED && !requests);
        else assert(result==LV_LOCKED);
        if(scenario!=7 && scenario!=8) assert(!memcmp(copy,raw,sizeof raw));
    }
    scenario=writes=requests=hdmi=pending=0; atomic_store(&live_cancel,0);
    fake_time=0; j.probe=1; assert(live_run(&j)==LV_OBSERVED && !writes); j.probe=0; fake_time=0;
    j.original.curve[0][1]++; assert(live_run(&j)==LV_REJECT && !writes); j.original=base;
    j.params[GAMMA]=1; assert(live_run(&j)==LV_REJECT && !writes); j.params[GAMMA]=0;
    j.params[RED]=0; assert(live_run(&j)==LV_REJECT && !writes); j.params[RED]=6;
    for(unsigned i=0;i<sizeof live_fields/sizeof *live_fields;i++) {
        if(live_fields[i].id==0x249 || live_fields[i].id==0x25b || live_fields[i].id==0x25f || live_fields[i].id==0x799) continue;
        fake_time=0; bad_field=live_fields[i].cell;
        assert(live_run(&j)==LV_NO_VIEW && !writes);
    }
    fake_time=0; bad_field=0; hdmi=1; assert(live_run(&j)==LV_REJECT && !writes); hdmi=0;
    fake_time=0; rec=1; assert(live_run(&j)==LV_REJECT && !writes); rec=0;
    fake_time=0; pending=1; assert(live_run(&j)==LV_REJECT && !writes); pending=0;
    fake_time=0; route[0]=3; assert(live_run(&j)==LV_REJECT && !writes); route[0]=1;
    fake_time=0; top_id=top_copy=0x407;
    assert(live_run(&j)==LV_NO_VIEW && !writes);
    fake_time=0; top_id=0; assert(live_run(&j)==LV_NO_VIEW && !writes);
    fake_time=0; top_copy=0; corrupt_ap=1; assert(live_run(&j)==LV_REJECT && !writes); corrupt_ap=0;
    fake_time=0; view_mode=3; extra=2; j.probe=PROBE_MOVIE;
    assert(live_run(&j)==LV_MOVIE && !writes);
    fake_time=0; j.probe=0; assert(live_run(&j)==LV_NO_VIEW && !writes);
    fake_time=0; view_mode=4; extra=0; j.probe=PROBE_PHOTO;
    for(unsigned i=0;i<3;i++) {
        top_id=top_copy=(unsigned[]){0x20,0x23,0x25}[i];
        fake_time=0; assert(live_run(&j)==LV_PHOTO && !writes);
    }
    fake_time=0; top_id=top_copy=0x21; assert(live_run(&j)==LV_NO_VIEW && !writes);
    fake_time=0; top_id=top_copy=0x20; bad_field=0x822a068; assert(live_run(&j)==LV_NO_VIEW && !writes);
    bad_field=top_id=top_copy=j.probe=0; view_mode=2;
    fake_time=1000; assert(live_run(&j)==LV_NO_VIEW && !writes);
    /* Results must be from the worker, not a new CP read under the menu. */
    Profile draft={.state=PRESENT};
    for(int variant=0;variant<3;variant++) {
        fake_time=0; j.probe=PROBE_STILL;
        draft.edit[RED]=variant?6:0;
        draft.edit[GAMMA]=variant==2?3:0;
        memcpy(j.params,draft.edit,sizeof j.params);
        live_job=j; live_worker(NULL);
        unsigned prior=reads;
        assert(live_action(scope,&draft));
        assert(!strcmp(scope[0].action_text,"Still 00"));
        assert(!strcmp(scope[2].action_text,variant?"512 -> 573":"512 -> 512"));
        if(variant==2) assert(strcmp(scope[3].action_text,"640 -> 640") && strcmp(scope[4].action_text,"1 / 156"));
        else assert(!strcmp(scope[4].action_text,variant?"1 / 156":"0 / 156"));
        draft.edit[GREEN]=1; assert(live_action(scope,&draft));
        assert(!strcmp(scope[2].action_text,"--")); draft.edit[GREEN]=0;
        assert(reads==prior && !writes);
    }
    fake_time=0; live_worker(NULL); live_action(live_menu+3,&draft); live_action(scope,&draft);
    assert(!strcmp(scope[4].action_text,"--") && !writes);
    atomic_store(&live_cancel,0); fake_time=0; top_id=top_copy=0x21;
    live_worker(NULL); live_action(scope,&draft);
    assert(!strcmp(scope[2].action_text,"--") && !writes);
    assert(!live_ap(BASE,TRIAL_STILL,1,NULL)); top_id=top_copy=0;
    puts("OK: worker sample simulation, neutral, red, gamma, stale draft, stop, failed probe and recovery veto");
    atomic_store(&live_status,LV_LOCKED);
    live_start(NULL,1); assert(atomic_load(&live_status)==LV_LOCKED && !writes);
    puts("OK: LCD live probe, bounded trial, exact rollback, late HDMI, cancel, expiry, foreign and failed writes");
}
