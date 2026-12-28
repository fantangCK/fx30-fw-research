/* Frozen FX30 matrix_label mapping. Pilot retains the optional BW label;
 * a display name does not imply that the tone engine is installed. */
static const struct {
    uint32_t rid;
    const char *stock;
    const char *labels[3]; /* FL2/FL3, Fuji, Leica; NULL keeps stock text */
} pilot_cl_labels[] = {
    {0x021c770c, "ST",  {NULL,  "Provia",         "Leica Classic"}},
    {0x021c69ba, "PT",  {NULL,  "Astia",          "Leica Contemporary"}},
    {0x021c6ab8, "VV",  {NULL,  "Velvia",         "Leica Eternal"}},
    {0x021c7864, "VV2", {NULL,  "Classic Neg.",   "Leica M9 CCD"}},
    {0x021c6cb6, "FL",  {NULL,  "Classic Chrome", "Leica Chrome"}},
    {0x021c69c6, "IN",  {"FL2", "Pro Neg. Hi",    "Leica Brass"}},
    {0x021c6b10, "SH",  {"FL3", "Eterna",         "Leica Teal"}},
    {0x021c7091, "BW",  {NULL,  "Acros",          "Leica Mono HC"}},
};

static inline const char *pilot_cl_matrix_label(uint32_t rid, int pack)
{
    if (pack < 1 || pack > 3) return NULL;
    for (size_t i = 0; i < sizeof pilot_cl_labels / sizeof pilot_cl_labels[0]; ++i)
        if (pilot_cl_labels[i].rid == rid)
            return pilot_cl_labels[i].labels[pack - 1];
    return NULL;
}

static inline const char *pilot_cl_matrix_text(const char *text, int pack)
{
    if (!text || pack < 1 || pack > 3) return NULL;
    for (size_t i = 0; i < sizeof pilot_cl_labels / sizeof pilot_cl_labels[0]; ++i)
        if (!strcmp(text, pilot_cl_labels[i].stock))
            return pilot_cl_labels[i].labels[pack - 1];
    return NULL;
}
