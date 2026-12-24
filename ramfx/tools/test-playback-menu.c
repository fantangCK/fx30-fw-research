/* Linux host test. Compile like test-og57-menu.c with and without RAMFX_PB_EXACT. */
#define main og57_test_main
#include "test-og57-menu.h"
#undef main
#include "../modules/menu/menu-runtime.h"
#include "../modules/menu/menu-recording.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int look, writes, reject;
int ramfx_cl_current(void) { return look; }
int ramfx_cl_select(int pack) {
    ++writes;
    if (reject) return -1;
    look=pack;
    return 0;
}
static int mode, live, calls, fail_call, is57;
static int normalize_calls, normalize_fail;
int ramfx_playback_peek(void) { return live; }
int ramfx_playback_normalize_stock(void)
{
    ++normalize_calls;
    if (normalize_fail) return -1;
    live=0;
    return 0;
}
int ramfx_og57_selected(void) { return is57; }
const char *ramfx_og4_issue(void) { return "OG issue"; }
int ramfx_og_mode(void) { return mode; }
const char *ramfx_og_playback_detail(void) { return "probe failed"; }
int ramfx_probe_playback(int target)
{
    if (++calls == fail_call) return -1;
    if (abs(live - target) > 1) return live;
    return live = target;
}

#ifdef RAMFX_PB_EXACT
static unsigned rate=3;
static uint32_t *mock_mode(void) { static uint32_t still; return &still; }
int ramfx_og_active(void) { return mode==-3; }
int ramfx_os_state(void) { return 0; }
const char *ramfx_os_select_current(uintptr_t b,int e) { abort(); }
int ramfx_record_read(uintptr_t b,struct ramfx_record_state *v) {
    *v=(struct ramfx_record_state){1,7,rate};
    return 1;
}
const char *ramfx_og_select_profile(uintptr_t b,unsigned profile) {
    mode=profile ? -3 : 0;
    is57=profile==RAMFX_OG_57K;
    return profile ? "OG ready: switch to Movie" : NULL;
}
static void test_pairs(void) {
    app_base=(uintptr_t)mock_mode-0x293c9e4u;
    mode=live=calls=fail_call=playback_state=playback_uncertain=0;
    assert(!select_pair(0) && !is57 && live==2);
    rate=1;
    assert(select_pair(1) && !is57 && live==2);
    rate=3;
    assert(!select_pair(1) && is57 && !live);
    fail_call=calls+3;
    assert(!strcmp(select_pair(0),"Previous Restored") && !live && is57);
    assert(!restore_video() && !live && !mode);
    fail_call=calls+3;
    assert(!strcmp(select_pair(0),"Standard Restored") && !live && !mode);
    puts("PASS linked OG/PB, mismatched rate and rollback");
}

static void test_recovery(void) {
    app_base=(uintptr_t)mock_mode-0x293c9e4u;
    mode=calls=fail_call=is57=0;
    normalize_calls=normalize_fail=0;
    playback_state=-1;
    playback_uncertain=0;
    live=2;
    assert(!restore_video() && !live && !mode && !normalize_calls);
    assert(!playback_state && !playback_uncertain);

    mode=calls=fail_call=0;
    playback_state=-1;
    playback_uncertain=1;
    live=-1;
    assert(!restore_video() && !live && !mode && normalize_calls==1);
    assert(!playback_state && !playback_uncertain);

    mode=calls=fail_call=0;
    normalize_fail=1;
    playback_state=-1;
    playback_uncertain=1;
    live=-1;
    const char *error=restore_video();
    assert(error && !strcmp(error,"probe failed"));
    assert(!mode && normalize_calls==2 && playback_state==-1 && playback_uncertain);
    normalize_fail=0;

    playback_state=-1;
    playback_uncertain=0;
    live=-1;
    assert(!restore_video() && !mode && normalize_calls==2);
    puts("PASS playback foreign-state recovery and continued OG restore");
}
#endif

int main(void)
{
#ifdef RAMFX_PB_EXACT
    const int on = 2;
#else
    const int on = 1;
#endif
    assert(!reset_look() && !writes);
    look=-1;
    assert(reset_look() && !writes);
    look=2; reject=1;
    assert(reset_look() && writes==1 && look==2);
    reject=0;
    assert(!reset_look() && writes==2 && !look);
    mode = RAMFX_OG_STOCK;
    assert(set_og_playback(1) && !calls);
    mode = -3;
    is57 = 1;
#ifdef RAMFX_PB_EXACT
    assert(set_og_playback(1) && !calls);
    mode = RAMFX_OG_57K;
    assert(set_og_playback(1) && !calls);
    mode = RAMFX_OG_S4K;
    assert(set_og_playback(1) && !live);
    mode = -3;
#else
    assert(set_og_playback(1) && !calls);
#endif
    is57 = 0;
    assert(!set_og_playback(1) && live==on);
    mode = RAMFX_OG_S4K;
    assert(!set_og_playback(1) && mode == RAMFX_OG_S4K && live == on);
    for (int start = 0; start <= on; ++start) {
        for (int enable = 0; enable <= 1; ++enable) {
            int target = enable * on;
            int steps = abs(start - target) == 2 ? 3 : 1;
            for (int failure = 0; failure <= steps; ++failure) {
                fail_call = failure;
                live = start;
                calls = 0;
                const char *error = set_og_playback(enable);
                if (fail_call) {
                    assert(error && !strcmp(error, "probe failed"));
                    assert(playback_state == -1 && calls == fail_call);
                    assert(live == (fail_call == 3 ? 1 : start));
                    fail_call = 0;
                    assert(!set_og_playback(enable));
                } else assert(!error && calls == steps);
                assert(live == target && playback_state == enable);
            }
        }
    }
#ifdef RAMFX_PB_EXACT
    test_pairs();
    test_recovery();
#endif
    printf("PASS playback transitions, failures and retries (on=%d)\n", on);
    return 0;
}
