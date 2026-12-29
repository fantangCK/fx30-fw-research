#define _GNU_SOURCE
#include "pilot_ui.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
PILOT_DECLARE_MODULE_MODEL();

/* Do not infer the port role from loaded drivers, or a USB disk from sdX alone. */
static int usb_bus(const char *s)
{
    if(strncmp(s,"usb",3)) return 0;
    size_t n=strspn(s+3,"0123456789");
    return n && (!s[3+n] || s[3+n]=='/');
}
static const char *host_state(const char *path)
{
    DIR *dir=opendir(path);
    if(!dir) return "Probe failed";
    const char *state="No root hub";
    errno=0;
    struct dirent *e;
    while((e=readdir(dir))) {
        if(usb_bus(e->d_name)) { state="Root hub active"; break; }
    }
    if(errno) state="Probe failed";
    closedir(dir);
    return state;
}
static int usb_ancestor(const char *s)
{
    while((s=strchr(s,'/'))) {
        ++s;
        if(usb_bus(s)) return 1;
    }
    return 0;
}
/* Match the kernel mount ID's major:minor field, not an arbitrary mount path.
 * A mount flag is not a write test. No block device is ever opened here. */
static const char *disk_state(const char *path,const char *mounts)
{
    char ids[32][32],target[1024],line[2048];
    size_t count=0;
    DIR *dir=opendir(path);
    if(!dir) return "Probe failed";
    int bad=0;
    for(;;) {
        errno=0;
        struct dirent *e=readdir(dir);
        if(!e) { bad=errno!=0; break; }
        const char *name=e->d_name;
        if(strncmp(name,"sd",2) || !name[2] || name[2]<'a' || name[2]>'z') continue;
        ssize_t n=readlinkat(dirfd(dir),name,target,sizeof target-1);
        if(n<=0 || n==(ssize_t)sizeof target-1) { bad=1; break; }
        target[n]=0;
        if(!usb_ancestor(target)) continue;
        if(count==32 || snprintf(line,sizeof line,"%s/%s/dev",path,name)>=(int)sizeof line) { bad=1; break; }
        FILE *dev=fopen(line,"re");
        if(!dev) { bad=1; break; }
        int ok=fgets(ids[count],sizeof ids[0],dev)!=NULL;
        fclose(dev);
        if(!ok) { bad=1; break; }
        char *id=ids[count];
        size_t a=strspn(id,"0123456789");
        if(!a || id[a]!=':') { bad=1; break; }
        size_t b=strspn(id+a+1,"0123456789");
        if(!b || id[a+b+1]!='\n') { bad=1; break; }
        id[a+b+1]=0;
        ++count;
    }
    closedir(dir);
    if(bad) return "Probe failed";
    if(!count) return "No USB disk";
    FILE *f=fopen(mounts,"re");
    if(!f) return "Probe failed";
    const char *state="Disk found";
    unsigned hits=0;
    while(fgets(line,sizeof line,f)) {
        if(!strchr(line,'\n')) { bad=1; break; }
        char *save=NULL,*fields[6];
        for(int i=0;i<6;i++) fields[i]=strtok_r(i?NULL:line," ",&save);
        if(!fields[5]) { bad=1; break; }
        for(size_t i=0;i<count;i++) if(!strcmp(fields[2],ids[i])) {
            if(!strncmp(fields[5],"rw,",3) || !strcmp(fields[5],"rw")) state="Mounted RW";
            else if(!strncmp(fields[5],"ro,",3) || !strcmp(fields[5],"ro")) state="Mounted RO";
            else bad=1;
            ++hits;
            break;
        }
    }
    bad=bad || ferror(f);
    fclose(f);
    return bad?"Probe failed":hits>1?"Multiple mounts":state;
}
/* FX30 6.01 extcon0 belongs to soc:fusb_otg. Never change port role. */
static const char *port_state(const char *name,const char *state,const char *bus)
{
    char line[80];
    FILE *f=fopen(name,"re");
    if(!f) return host_state(bus);
    int match=fgets(line,sizeof line,f) && !strcmp(line,"soc:fusb_otg\n");
    fclose(f);
    if(!match) return "Probe failed";
    f=fopen(state,"re");
    if(!f) return "Probe failed";
    int h=-1,d=-1,bad=0;
    while(fgets(line,sizeof line,f)) {
        int *value=NULL;
        const char *v=NULL;
        if(!strncmp(line,"USB_HOST=",9)) { value=&h; v=line+9; }
        else if(!strncmp(line,"USB=",4)) { value=&d; v=line+4; }
        else continue;
        if(*value!=-1 || (strcmp(v,"0\n") && strcmp(v,"1\n"))) { bad=1; break; }
        *value=*v-'0';
    }
    bad=bad || ferror(f);
    fclose(f);
    if(bad || h<0 || d<0 || (h && d)) return "Probe failed";
    if(d) return "USB device mode";
    if(!h) return "No role active";
    const char *hub=host_state(bus);
    if(!strcmp(hub,"No root hub")) return "Host, no hub";
    return hub;
}
static void host(PilotUiOption *o,void *unused)
{
    (void)unused;
    o->action_text=port_state("/sys/class/extcon/extcon0/name","/sys/class/extcon/extcon0/state",
                              "/sys/bus/usb/devices");
}
static void disk(PilotUiOption *o,void *unused)
{
    (void)unused;
    o->action_text=disk_state("/sys/class/block","/proc/self/mountinfo");
}
static PilotUiOption options[]={
    {.label="USB Host Status",.kind=PILOT_UI_OPT_ACTION,.action_text="Check",.on_change=host},
    {.label="USB Disk Status",.kind=PILOT_UI_OPT_ACTION,.action_text="Check",.on_change=disk}
};
__attribute__((visibility("default"))) PilotStatus pilot_module_init(const PilotApi *api)
{
    if(!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof *api)
        return PILOT_STATUS_INVALID_ARGUMENT;
    return pilot_ui_register_options("pilot_usb_storage.so",options,2);
}
