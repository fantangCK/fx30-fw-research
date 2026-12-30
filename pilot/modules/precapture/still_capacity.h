#ifndef PILOT_PRECAPTURE_STILL_CAPACITY_H
#define PILOT_PRECAPTURE_STILL_CAPACITY_H

typedef struct {
    unsigned mode, allowed, drive, speed, format, raw_type, electronic;
} FxStillProfile;

typedef struct {
    unsigned pool_units, units_per_frame, reserve, verified;
} FxStillPool;

typedef struct {
    unsigned requested, frames, reserve;
} FxStillPlan;

static inline int fx_still_profile_ok(const FxStillProfile *p)
{
    return p && p->mode == 2 && p->allowed == 1 && p->drive == 1 &&
           p->speed == 0 && p->format == 1 && p->raw_type == 5 &&
           p->electronic == 1;
}

/* Reserve is in pool units. A rejected request clears any previous plan. */
static inline int fx_still_plan(const FxStillProfile *p, const FxStillPool *pool,
                                unsigned window_ms, unsigned frame_limit,
                                FxStillPlan *out)
{
    unsigned requested, reserve, available, units;

    if (!out)
        return 0;
    *out = (FxStillPlan){0, 0, 0};
    if (!fx_still_profile_ok(p) || !pool || pool->verified != 1)
        return 0;

    if (window_ms) {
        if (window_ms > 5000 || frame_limit != 0)
            return 0;
        requested = (window_ms * 11u + 999u) / 1000u;
    } else {
        if (frame_limit != 1 && frame_limit != 3 && frame_limit != 5 && frame_limit != 10)
            return 0;
        requested = frame_limit;
    }

    /* Two reserved frames and one usable frame must fit before doubling. */
    units = pool->units_per_frame;
    if (!units || pool->reserve < units || units > pool->pool_units / 3u)
        return 0;
    reserve = 2u * units;
    if (pool->reserve > reserve)
        reserve = pool->reserve;
    if (reserve >= pool->pool_units)
        return 0;

    available = (pool->pool_units - reserve) / units;
    if (available > 32)
        available = 32;
    if (!available || frame_limit > available)
        return 0;

    out->requested = requested;
    out->frames = requested < available ? requested : available;
    out->reserve = reserve;
    return 1;
}

#endif
