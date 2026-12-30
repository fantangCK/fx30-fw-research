#include <assert.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>

#include "../precapture/still_capacity.h"

static const FxStillProfile fx30 = {2, 1, 1, 0, 1, 5, 1};
static const FxStillPool ample = {1000, 10, 10, 1};

static void reject(const FxStillProfile *profile, const FxStillPool *pool,
                   unsigned ms, unsigned limit)
{
    FxStillPlan plan = {10, 10, 20};
    assert(fx_still_plan(profile, pool, ms, limit, &plan) == 0);
    assert(plan.requested == 0 && plan.frames == 0 && plan.reserve == 0);
}

static void expect(FxStillPool pool, unsigned ms, unsigned limit,
                   unsigned requested, unsigned frames, unsigned reserve)
{
    FxStillPlan plan = {0, 0, 0};
    assert(fx_still_plan(&fx30, &pool, ms, limit, &plan) == 1);
    assert(plan.requested == requested);
    assert(plan.frames == frames);
    assert(plan.reserve == reserve);
}

static void test_profile(void)
{
    const FxStillProfile other[] = {
        {1, 1, 1, 0, 1, 5, 1}, {2, 0, 1, 0, 1, 5, 1},
        {2, 1, 2, 0, 1, 5, 1}, {2, 1, 1, 1, 1, 5, 1},
        {2, 1, 1, 0, 2, 5, 1}, {2, 1, 1, 0, 1, 4, 1},
        {2, 1, 1, 0, 1, 5, 0}, {2, 2, 1, 0, 1, 5, 1},
        {2, 1, 1, 0, 1, 5, 2}
    };
    size_t i;
    assert(fx_still_profile_ok(&fx30) == 1);
    assert(fx_still_profile_ok(NULL) == 0);
    reject(NULL, &ample, 1, 0);
    reject(&fx30, NULL, 1, 0);
    assert(fx_still_plan(&fx30, &ample, 1, 0, NULL) == 0);
    for (i = 0; i < sizeof other / sizeof other[0]; ++i) {
        assert(fx_still_profile_ok(&other[i]) == 0);
        reject(&other[i], &ample, 0, 5);
    }
}

static void test_request(void)
{
    reject(&fx30, &ample, 0, 0);
    reject(&fx30, &ample, 1, 5);
    reject(&fx30, &ample, 5001, 0);
    reject(&fx30, &ample, UINT_MAX, 0);
    expect(ample, 0, 1, 1, 1, 20);
    expect(ample, 0, 3, 3, 3, 20);
    reject(&fx30, &ample, 0, 2);
    reject(&fx30, &ample, 0, 6);
    reject(&fx30, &ample, 0, 11);
    expect(ample, 1, 0, 1, 1, 20);
    expect(ample, 90, 0, 1, 1, 20);
    expect(ample, 91, 0, 2, 2, 20);
    expect(ample, 1000, 0, 11, 11, 20);
    expect(ample, 1001, 0, 12, 12, 20);
    expect(ample, 5000, 0, 55, 32, 20);
}

static void test_capacity(void)
{
    const FxStillPool invalid[] = {
        {100, 10, 10, 0}, {100, 10, 10, 2}, {100, 0, 10, 1},
        {100, 10, 9, 1}, {0, 10, 10, 1}, {19, 10, 10, 1},
        {20, 10, 20, 1}, {29, 10, 10, 1}, {100, 10, 101, 1},
        {UINT_MAX, UINT_MAX / 2 + 1, UINT_MAX / 2 + 1, 1}
    };
    const FxStillPool five = {70, 10, 10, 1};
    const FxStillPool short_five = {69, 10, 10, 1};
    const FxStillPool short_ten = {124, 10, 25, 1};
    size_t i;
    for (i = 0; i < sizeof invalid / sizeof invalid[0]; ++i)
        reject(&fx30, &invalid[i], 1, 0);

    expect((FxStillPool){30, 10, 19, 1}, 5000, 0, 55, 1, 20);
    expect(short_five, 1000, 0, 11, 4, 20);
    reject(&fx30, &short_five, 0, 5);
    expect(five, 0, 5, 5, 5, 20);
    expect(short_ten, 1000, 0, 11, 9, 25);
    reject(&fx30, &short_ten, 0, 10);
    expect((FxStillPool){125, 10, 25, 1}, 0, 10, 10, 10, 25);
    expect((FxStillPool){UINT_MAX, 1, UINT_MAX - 5, 1}, 0, 5, 5, 5, UINT_MAX - 5);
    expect((FxStillPool){UINT_MAX, UINT_MAX / 3, UINT_MAX / 3, 1},
           1000, 0, 11, 1, 2 * (UINT_MAX / 3));
}

int main(void)
{
    test_profile();
    test_request();
    test_capacity();
    puts("still_capacity: PASS");
    return 0;
}
