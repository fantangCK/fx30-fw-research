/* Sony IDs, not the encoded data rate. Pilot 827b900 video_mode_menu.h:
 * no PAL HS25 bank, no HS 4:2:2 or HS 30M, no 30/50/60p or DCI. */
#pragma once
/* FX30-only opt-in: the 5.7K table already contains HEVC comb 7 and
 * descriptors 406/537. Keep the upstream 420-only policy by default. */
#ifndef PILOT_OG57_HS422_LAB
#define PILOT_OG57_HS422_LAB 0
#endif
#if PILOT_OG57_HS422_LAB && !(PILOT_OG_UNIFIED && PILOT_OG57_LAB && PILOT_OG57_HS_LAB)
#error OG57 HS422 requires unified Movie57 and HS24 support
#endif
static inline unsigned og57_codecs(unsigned region)
{
    if (region>1) return 0;
    unsigned mask=(1u<<7)|(1u<<9);
#if PILOT_OG57_HS_LAB
    if (!region) mask|=1u<<6;
#endif
    return mask;
}
static inline int og57_quality(const struct bank *b,unsigned q)
{
    if (b==&bank_hs24) return q==17 || q==24 ||
        (PILOT_OG57_HS422_LAB && (q==16 || q==23));
    if (b==&bank_s24) return q==16 || q==18 || q==22;
    if (b==&bank_s25) return q==14 || q==18 || q==22;
    return (b==&bank_si24 && q==6) || (b==&bank_si25 && q==5);
}
static inline unsigned og57_hs_target(unsigned q)
{
    if (og57_quality(&bank_hs24,q)) return q;
    return q==16 ? 17 : 24;
}
static inline const char *og57_label(unsigned fmt,unsigned q)
{
    /* q16 is shared by AVC and HEVC. Never infer the codec from q alone. */
    if (fmt==6 && PILOT_OG57_HS422_LAB) {
        if (q==16) return "HS 320M 422 10bit";
        if (q==23) return "HS 50M 422 10bit";
    }
    switch(q) {
    case 17: return "HS 320M 420 10bit";
    case 24: return "HS 50M 420 10bit";
    case 14: case 16: return "S 320M 422 10bit";
    case 18: return "S 320M 420 8bit";
    case 22: return "S 60M 420 8bit";
    case 5: return "S-I 250M 422 10bit";
    case 6: return "S-I 240M 422 10bit";
    default: return "Unavailable";
    }
}
