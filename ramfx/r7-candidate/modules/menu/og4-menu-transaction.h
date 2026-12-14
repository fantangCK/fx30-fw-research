#ifndef RAMFX_OG4_MENU_TRANSACTION_H
#define RAMFX_OG4_MENU_TRANSACTION_H
enum og4_stage { OG4_SENSOR, OG4_OUTPUT, OG4_ENCODER, OG4_PREVIEW, OG4_PLAYBACK, OG4_COUNT };
enum og4_state { OG4_STOCK, OG4_ON, OG4_RECOVERY };
struct og4_backend {
    int (*check)(void *ctx, enum og4_stage stage, int want_on);
    int (*set)(void *ctx, enum og4_stage stage, int want_on);
    void *ctx;
};
struct og4_tx {
    unsigned attempted;
    enum og4_state state;
};
int og4_menu_set(struct og4_tx *tx, const struct og4_backend *ops, int enable);
#endif
