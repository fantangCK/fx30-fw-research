#include "menu-feature-runtime.h"
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#include <stdio.h>
#include <string.h>
extern int ramfx_sensor_snapshot(unsigned char out[7]);
extern int ramfx_og57_selected(void);
extern char action_text[SLOT_COUNT][32];

static int ramfx_parse_millidegrees(const char *s, int *out)
{
    int sign=1, n=0;
    if (*s=='-') { sign=-1; ++s; }
    if (*s<'0' || *s>'9') return 0;
    while (*s>='0' && *s<='9') {
        if (n > 150000) return 0;
        n=n*10+(*s++-'0');
    }
    if ((*s && *s!='\n') || sign*n < -40000) return 0;
    *out=sign*n;
    return 1;
}

void ramfx_temperature_info(unsigned slot)
{
    int found=0, zone=0, hottest=0;
    char text[24];
    for (int i=0; i<32; ++i) {
        char path[96], buf[24];
        int len=snprintf(path,sizeof path,"/sys/class/thermal/thermal_zone%d/temp",i);
        if (len<0 || (size_t)len>=sizeof path) continue;
        int fd=open(path,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
        if (fd<0) continue;
        ssize_t n=read(fd,buf,sizeof buf-1); close(fd);
        if (n<=0 || n >= (ssize_t)sizeof buf-1) continue;
        buf[n]=0;
        int mc;
        if (ramfx_parse_millidegrees(buf,&mc) && (!found || mc>hottest)) { found=1; zone=i; hottest=mc; }
    }
    if (!found) snprintf(text,sizeof text,"Unavailable");
    else {
        unsigned tenth=(unsigned)(abs(hottest)+50)/100;
        snprintf(text,sizeof text,"Z%d %s%u.%u C",zone,hottest<0?"-":"",tenth/10,tenth%10);
    }
    snprintf(action_text[slot],32,"%s",text);
}
/* feature runtime helpers; included by native-menu.c to preserve the current ABI build. */
static char sensor_labels[4][32];
void capture_sensor(unsigned n)
{
    unsigned char v[7] = {0};
    int rc = ramfx_sensor_snapshot(v);
    const char *state = rc == 11 ? "A000-like" : rc == 12 ? "A100-like" :
        rc == 0 ? "Other" : rc == -2 ? "Read failed" : rc == -3 ? "Guard mismatch" :
        rc == -4 ? "Unstable" : "Setup failed";
    snprintf(sensor_labels[n], 32, "%c: Shadow %s", 'A'+n, state);
    char *raw = sensor_labels[n+2];
    if (rc < 0) snprintf(raw, 32, "%c: no data", 'A'+n);
    else snprintf(raw, 32, "%c: %02X %02X %02X %02X %02X %02X %02X", 'A'+n,
                  v[0],v[1],v[2],v[3],v[4],v[5],v[6]);
}
#ifdef RAMFX_SENSOR_TRACE
extern void ramfx_trace_menu(int, char [4][32]);
extern int ramfx_trace_busy(void);
static char trace_labels[4][32];
#ifdef RAMFX_PARAMS_V5
#ifdef RAMFX_PARAMS_V6
extern void ramfx_param_next(char [4][32]);
#endif
extern void ramfx_param_snapshot(char [4][32]);
static char param_labels[4][32]={"A000: not read","A100: not read","","Table only / read only"};
#endif
#endif
void snapshot_labels(void)
{
#ifdef RAMFX_SENSOR_TRACE
    if (cur_level == LV_TRACE) ramfx_trace_menu(-1, trace_labels);
#endif
    unsigned fan = (cur_level == LV_VERSION || cur_level == LV_FAN) ? ramfx_fan_get(app_base) : 4;
    int video = cur_level == LV_OG || cur_level == LV_CAT || cur_level == LV_REC;
    int og = video ? ramfx_og_mode() : 0, os = video ? ramfx_os_state() : 0;
    int mode = mode_slot(og, os);
    if (og == -3 && !os) mode = ramfx_og57_selected() ? 2 : 1;
    struct ramfx_record_state current;
    int valid = video && ramfx_record_read(app_base, &current);
    selected_slot = 0;
    for (uint32_t i = 0; i < SLOT_COUNT; ++i) {
        if (i >= rows_at(cur_level)) {
            action_text[i][0] = 0;
            continue;
        }
        const struct rowdef *r = &level_rows[cur_level][i];
        int active = 0;
        const char *label = r->label;
#ifdef RAMFX_SENSOR_TRACE
        if (cur_level == LV_TRACE && i >= 2) label = trace_labels[i-2];
#endif
#ifdef RAMFX_SENSOR_LAB
        if (cur_level == LV_SENSOR && i >= 2 && sensor_labels[i-2][0])
            label = sensor_labels[i-2];
#endif
#ifdef RAMFX_PARAMS_V5
        if (cur_level == LV_ADC14 && r->action == ACT_INFO && i >= 1 && i <= 4) label = param_labels[i-1];
#else
        if (cur_level == LV_ADC14 && r->action == ACT_INFO)
            label = ramfx_adc14_status();
#endif
        char rec_label[32];
#ifdef RAMFX_SELECT_V7
        if (cur_level == LV_TRACE && i == 0) {
#ifdef RAMFX_WATCH_V8
            snprintf(rec_label,sizeof(rec_label),"Watch 15s Target:%s",ramfx_raw_target(app_base));
#else
            snprintf(rec_label,sizeof(rec_label),"Start 8s Target: %s",ramfx_raw_target(app_base));
#endif
            label = rec_label;
        }
#endif
        if (cur_level == LV_CAT) {
            if (r->value == LV_OG)
                snprintf(rec_label,sizeof(rec_label),"Video Mode: %s", mode < 0 ? "Check" :
                         mode == 2 ? "5.7K OG" : mode == 1 ? "4K OG" : mode == 3 ? "OS" : "Standard");
            else if (r->value == LV_REC)
                snprintf(rec_label,sizeof(rec_label),"Recording: %s",valid ? ramfx_record_rate_label(current.rate) : "--");
            else if (r->value == LV_RAW || r->value == LV_BURST || r->value == LV_LOOKS) {
                const char *value = "--";
                for (unsigned j=0; j<level_count[r->value]; ++j) {
                    const struct rowdef *opt = &level_rows[r->value][j];
                    if (r->value == LV_RAW ? ramfx_raw_selected(app_base,opt->value) :
                        r->value == LV_BURST ? ramfx_burst_selected(app_base,opt->value) :
                        ramfx_cl_current() == opt->value) { value=opt->action==ACT_RAW && !opt->value ? "Uncompressed" : opt->label; break; }
                }
                snprintf(rec_label,sizeof(rec_label),"%s: %.17s",label,value);
            } else snprintf(rec_label,sizeof(rec_label),"%s",label);
            label=rec_label;
        } else if (cur_level == LV_VERSION && r->action == ACT_OPEN && r->value == LV_FAN) {
            snprintf(rec_label,sizeof(rec_label),"Fan Control: %s",fan < 4 ? level_rows[LV_FAN][fan].label : "--");
            label = rec_label;
        } else if (cur_level == LV_FAN) {
            active = fan == i;
#ifdef RAMFX_DIAGNOSTICS
            /* 4 is the unavailable sentinel, not the Still Fan submenu. */
            if (i == 4) active = 0;
        } else if (cur_level == LV_DIAG) {
            if (i == 0) label = last_error;
            if (i == 1) label = ramfx_cl_failure();
#ifdef RAMFX_LOOK_CHECK
            if (i==2) label=check_result;
            if (i==0) {
                snprintf(rec_label,sizeof rec_label,"Names %X Help %X",
                         __atomic_load_n(&look_names,__ATOMIC_RELAXED),
                         __atomic_load_n(&look_help,__ATOMIC_RELAXED));
                label=rec_label;
            }
#else
            if (i==2) {
                struct ramfx_record_state state;
                int current_mode=ramfx_og_mode();
                label="Check OG Mode";
                if ((current_mode==-3 || current_mode==RAMFX_OG_57K || current_mode==RAMFX_OG_S4K) &&
                    ramfx_record_read(app_base,&state) && playback_record_ok(&state,ramfx_og57_selected())) {
                    snprintf(rec_label,sizeof(rec_label),"%s OG %s",ramfx_og57_selected()?"5.7K":"4K",
                             ramfx_record_rate_label(state.rate));
                    label=rec_label;
                }
            }
#endif
#endif
        } else if (cur_level == LV_REC) {
            if (!valid) label="Read Failed";
            else if (r->action == ACT_INFO) label=current.region ? "TV System: PAL" : "TV System: NTSC";
            else if (r->value == LV_HS200M) {
                snprintf(rec_label,sizeof(rec_label),"HS Rung: %s",ramfx_hs200m_current() ? "200M" : "45M");
                label=rec_label;
            } else if (r->value == LV_REC_RES) {
                unsigned res=ramfx_record_resolution(current.format);
                label=mode==2 ? "Resolution: 5.7K" : res==0 ? "Resolution: HD" :
                      res==1 ? "Resolution: 4K" : "Resolution: DCI";
            } else if (r->value == LV_REC_CODEC) {
                label=current.format==6 ? "Codec: XAVC HS" : current.format<=8 ? "Codec: XAVC S" : "Codec: XAVC S-I";
            } else if (r->value == LV_REC_RATE) {
                snprintf(rec_label,sizeof(rec_label),"Frame Rate: %s",ramfx_record_rate_label(current.rate));
                label=rec_label;
            }
        } else if (r->action==ACT_QUALITY) {
            label=ramfx_quality_label(quality_profile,r->value);
            active=ramfx_quality_selected(app_base,quality_profile,r->value);
        } else if (r->action==ACT_HS200M) {
            if (r->value == 2) {
                snprintf(rec_label,sizeof(rec_label),"Toggle: %s",ramfx_hs200m_current() ? "200M" : "45M");
                label=rec_label;
            } else
                active=ramfx_hs200m_current()==(int)r->value;
        } else if (r->action==ACT_REC_PICK) {
            unsigned val=rec_items[i];
            if (cur_level==LV_REC_RES) {
                label=ramfx_record_resolution_label(val);
                active=ramfx_record_resolution(rec_start.format)==val;
            } else if (cur_level==LV_REC_CODEC) {
                label=val==11 ? "XAVC S-I DCI" : ramfx_record_format_label(val);
                active=rec_start.format==val;
            } else {
                label=ramfx_record_rate_label(val);
                active=rec_start.format==rec_next_format && rec_start.rate==val;
            }
        } else if (r->action == ACT_RAW) {
            active = ramfx_raw_selected(app_base, r->value);
#ifdef RAMFX_SELECT_V7
            if (active) {
                snprintf(rec_label,sizeof(rec_label),"%.12s Target:%s",r->label,ramfx_raw_target(app_base));
                label = rec_label;
            }
#endif
        } else if (r->action == ACT_BURST)
            active = ramfx_burst_selected(app_base, r->value);
        else if (r->action == ACT_LOOK)
            active = ramfx_cl_current() == (int)r->value;
        else if (cur_level == LV_OG) {
            active = mode == (int)i;
#if defined(RAMFX_QEMU_PLAYBACK) && defined(RAMFX_PB_EXACT)
            if (active && (i==1 || i==2) && !playback_matches(i==2)) {
                active=0;
                label="Restore Standard";
            }
#endif
            if (!active && mode_block(i,og,os,valid ? &current : NULL)) {
                snprintf(rec_label,sizeof(rec_label),"%s -",label);
                label=rec_label;
            }
        }
        if (cur_level==LV_REC && r->value==LV_QUALITY && valid) {
            unsigned profile=ramfx_quality_current(app_base);
            label="Bitrate: --";
            for (unsigned j=0; j<ramfx_quality_count(profile); ++j) {
                if (!ramfx_quality_selected(app_base,profile,j)) continue;
                const char *q=ramfx_quality_label(profile,j);
                snprintf(rec_label,sizeof(rec_label),"Bitrate: %.*s",(int)strcspn(q," "),q);
                label=rec_label;
                break;
            }
        }
        if (active) selected_slot=i;
        snprintf(action_text[i], sizeof(action_text[i]), "%.29s%s",
                 label, active ? " *" : "");
    }
#ifdef RAMFX_DIAGNOSTICS
    if (cur_level==LV_DIAG) pb_trace_labels(action_text);
#endif
}



