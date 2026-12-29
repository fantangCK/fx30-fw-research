/* The frozen SDK owns the render lock and the validated LCD presenter.
 * Canvas owns all graphics. Only install the existing FX30 frame callback
 * on explicit use, never from the module loader. Both DSOs live until exit. */
static void (*fx_canvas_update)(void *);
static void (*fx_canvas_consume)(void);
static int (*fx_canvas_requested)(void);
static void fx_canvas_frame(void *ws)
{
    if(fx_canvas_requested() && !pthread_mutex_trylock(&g_lv_render_lock)) {
        fx_canvas_consume();
        pthread_mutex_unlock(&g_lv_render_lock);
    }
    fx_canvas_update(ws);
}
__attribute__((visibility("default")))
int pilot_fx30_canvas_host_v1(int (*active)(void),void (*consume)(void),void (*update)(void *))
{
    if(!g_lv_ui_available || !active || !consume || !update) return 0;
    if(fx_canvas_consume) return fx_canvas_requested==active && fx_canvas_consume==consume && fx_canvas_update==update;
    fx_canvas_requested=active;
    fx_canvas_update=update;
    fx_canvas_consume=consume;
#ifdef __aarch64__
    /* FX30 6.01 only. Leave foreign slots intact; presenter still works. */
    uintptr_t slot=g_appfw_base+0x47d0eb8u,cur=0;
    int hooked=g_appfw_base && g_api && g_api->memory_read && g_api->memory_patch &&
        g_api->memory_read(slot,&cur,sizeof cur)==PILOT_STATUS_OK &&
        cur==(uintptr_t)update &&
        patch_got_ptr(slot,cur,(uintptr_t)fx_canvas_frame)==PILOT_STATUS_OK;
    ui_log(hooked ? "FX30_CANVAS_FRAME update=1" : "FX30_CANVAS_FRAME presenter only");
#else
    (void)fx_canvas_frame;
#endif
    return 1;
}
