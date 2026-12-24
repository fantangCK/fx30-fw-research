#ifndef RAMFX_OG4_PLAYBACK_H
#define RAMFX_OG4_PLAYBACK_H
int ramfx_probe_playback(int requested);
int ramfx_playback_peek(void);
int ramfx_playback_normalize_stock(void);
const char *ramfx_og_playback_detail(void);
#endif
