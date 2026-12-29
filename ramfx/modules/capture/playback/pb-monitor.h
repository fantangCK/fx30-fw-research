#ifndef RAMFX_PB_MONITOR_H
#define RAMFX_PB_MONITOR_H
int ramfx_probe_playback(int requested);
const char *ramfx_og_playback_detail(void);
const char *pb_toggle_trace(void);
void pb_trace_labels(char text[][32]);
#endif
