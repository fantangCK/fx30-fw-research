#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "../menu_cl_labels.inc"

static void check(const char *actual, const char *expected)
{
    assert(expected ? actual && !strcmp(actual, expected) : !actual);
}

int main(void)
{
    /* Frozen FX30 reference, including the optional BW display row. */
    static const struct { uint32_t rid; const char *token, *label[3]; } cases[] = {
        {0x021c770c, "ST",  {NULL, "Provia", "Leica Classic"}},
        {0x021c69ba, "PT",  {NULL, "Astia", "Leica Contemporary"}},
        {0x021c6ab8, "VV",  {NULL, "Velvia", "Leica Eternal"}},
        {0x021c7864, "VV2", {NULL, "Classic Neg.", "Leica M9 CCD"}},
        {0x021c6cb6, "FL",  {NULL, "Classic Chrome", "Leica Chrome"}},
        {0x021c69c6, "IN",  {"FL2", "Pro Neg. Hi", "Leica Brass"}},
        {0x021c6b10, "SH",  {"FL3", "Eterna", "Leica Teal"}},
        {0x021c7091, "BW",  {NULL, "Acros", "Leica Mono HC"}},
    };
    for (int pack = -1; pack <= 4; ++pack) {
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
            const char *want = pack >= 1 && pack <= 3 ? cases[i].label[pack-1] : NULL;
            check(pilot_cl_matrix_label(cases[i].rid, pack), want);
            check(pilot_cl_matrix_text(cases[i].token, pack), want);
        }
        check(pilot_cl_matrix_label(0, pack), NULL);
        check(pilot_cl_matrix_text(NULL, pack), NULL);
        check(pilot_cl_matrix_text("NT", pack), NULL);
        check(pilot_cl_matrix_text("SE", pack), NULL);
        check(pilot_cl_matrix_text("ST extra", pack), NULL);
    }
}
