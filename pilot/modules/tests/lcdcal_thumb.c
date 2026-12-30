// SPDX-License-Identifier: GPL-3.0-only
/* Freestanding test entry, linked at a synthetic address for Unicorn only. */
#include "../lcdcal/fx30_output.h"
__attribute__((section(".text.entry")))
int replay_filter(LcdCpStage *s,const LcdCpPlan *p,const LcdCpRoute *r)
{
    return lcd_cp_filter(s,p,r);
}
