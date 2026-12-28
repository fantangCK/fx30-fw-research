#pragma once
#ifndef PILOT_OG_PROXY_TEST
#define PILOT_OG_PROXY_TEST 0
#endif
#ifndef PILOT_OG57_MOVIE_LAB
#define PILOT_OG57_MOVIE_LAB 0
#endif
#if !PILOT_OG_UNIFIED && ((PILOT_OG57_MOVIE_LAB && (PILOT_OG_PROXY_TEST || PILOT_OG4_ORDER_LAB || PILOT_OG50_LAB || PILOT_HS_PROFILE_LAB)) || (PILOT_OG_PROXY_TEST && PILOT_HS_PROFILE_LAB))
#error Build one video experiment at a time
#endif
static inline int og_proxy_allowed(unsigned value,int is57)
{
    return value==1 || (PILOT_OG_PROXY_TEST && !is57 && value==0);
}
static inline int og57_context(unsigned mode,int visible,int inhibited,int normal)
{
    return mode==0 || (PILOT_OG57_MOVIE_LAB && mode==1 && visible && !inhibited && normal);
}
