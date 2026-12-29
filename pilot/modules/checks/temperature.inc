/* Read-only fallbacks. Never issue Sony commands or adjust thermal policy. */
#include <dirent.h>
#include <errno.h>
struct temp_report {
    unsigned missing,denied,invalid,io,seen;
    int count,selected,mc;
    char tag[24],max_tag[24];
    int max_mc;
};
static void temp_error(struct temp_report *r,int e)
{
    if (e==ENOENT || e==ENOTDIR) r->missing++;
    else if (e==EPERM || e==EACCES) r->denied++;
    else if (e==EINVAL || e==ERANGE) r->invalid++;
    else r->io++;
}
static int temp_string(const char *path,char *buf,size_t cap)
{
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
    if (fd<0) return errno;
    ssize_t n=read(fd,buf,cap-1);
    int err=errno;
    close(fd);
    if (n<0) return err;
    if (!n || (size_t)n>=cap-1 || memchr(buf,0,n)) return EINVAL;
    buf[n]=0;
    return 0;
}
static void temp_add(struct temp_report *r,const char *tag,int mc,int pick)
{
    if (!r->count || mc>r->max_mc) {
        snprintf(r->max_tag,sizeof r->max_tag,"%s",tag);
        r->max_mc=mc;
    }
    if (!r->count || (pick<0 ? mc>r->mc : pick==r->count)) {
        snprintf(r->tag,sizeof r->tag,"%s",tag);
        r->mc=mc; r->selected=r->count;
    }
    r->count++;
    if (pilot_log && pilot_log->print) {
        char line[96];
        snprintf(line,sizeof line,"THERMAL_V2 src=%s mc=%d",tag,mc);
        pilot_log->print(line);
    }
}
static int temp_index(const char *name,const char *prefix,const char *suffix,unsigned *out)
{
    size_t n=strlen(prefix);
    if (strncmp(name,prefix,n)) return 0;
    name+=n;
    if (*name<'0' || *name>'9') return 0;
    unsigned value=0;
    while (*name>='0' && *name<='9') {
        value=value*10+(*name++-'0');
        if (value>999) return 0;
    }
    if (strcmp(name,suffix)) return 0;
    *out=value;
    return 1;
}
static void temp_class(struct temp_report *r,const char *root,int battery,int pick)
{
    DIR *d=opendir(root);
    if (!d) { temp_error(r,errno); return; }
    struct dirent *e;
    for(unsigned i=0;i<64 && (e=readdir(d));i++) {
        const char *name=e->d_name;
        if (*name=='.' || strlen(name)>32) continue;
        char path[320],buf[48],tag[24];
        if (battery) {
            snprintf(path,sizeof path,"%s/%s/type",root,name);
            int err=temp_string(path,buf,sizeof buf);
            if (err) { temp_error(r,err); continue; }
            if (strcmp(buf,"Battery\n") && strcmp(buf,"Battery")) continue;
            r->seen++;
            snprintf(path,sizeof path,"%s/%s/temp",root,name);
            err=temp_string(path,buf,sizeof buf);
            if (err) { temp_error(r,err); continue; }
            int deci;
            if (!parse_temp(buf,&deci) || deci < -400 || deci>1500) { r->invalid++; continue; }
            snprintf(tag,sizeof tag,"BAT:%.14s",name);
            temp_add(r,tag,deci*100,pick);
            continue;
        }
        unsigned id;
        if (!temp_index(name,"hwmon","",&id)) continue;
        for(int legacy=0;legacy<=1;legacy++) {
            char dir[256];
            snprintf(dir,sizeof dir,"%s/%s%s",root,name,legacy?"/device":"");
            DIR *h=opendir(dir);
            if (!h) { temp_error(r,errno); continue; }
            int before=r->count;
            struct dirent *f;
            for(unsigned j=0;j<192 && (f=readdir(h));j++) {
                unsigned channel;
                if (!temp_index(f->d_name,"temp","_input",&channel)) continue;
                snprintf(buf,sizeof buf,"temp%u_input",channel);
                if (strcmp(buf,f->d_name)) continue;
                r->seen++;
                snprintf(path,sizeof path,"%s/temp%u_fault",dir,channel);
                int err=temp_string(path,buf,sizeof buf);
                if (err && err!=ENOENT) { temp_error(r,err); continue; }
                if (!err && strcmp(buf,"0\n") && strcmp(buf,"0")) { r->invalid++; continue; }
                snprintf(path,sizeof path,"%s/temp%u_input",dir,channel);
                err=temp_string(path,buf,sizeof buf);
                if (err) { temp_error(r,err); continue; }
                int mc;
                if (!parse_temp(buf,&mc)) { r->invalid++; continue; }
                snprintf(tag,sizeof tag,"H%u:T%u",id,channel);
                temp_add(r,tag,mc,pick);
            }
            closedir(h);
            if (r->count>before) break;
        }
    }
    closedir(d);
}
static const char *temp_reason(const struct temp_report *r)
{
    if (r->denied) return "Access denied";
    if (r->io) return "Temp read error";
    if (r->invalid) return "Invalid reading";
    return "No temp node";
}

/* A generic thermal maximum cannot identify the enclosure. Only a named
 * body zone has a kernel-defined millidegree unit. No calibration guessing. */
static int body_zone(const char *root,int *mc)
{
    DIR *dir=opendir(root);
    if(!dir) return 0;
    int found=0;
    struct dirent *entry;
    for(unsigned n=0;n<128 && (entry=readdir(dir));n++) {
        unsigned id;
        if(!temp_index(entry->d_name,"thermal_zone","",&id)) continue;
        char path[320],buf[48];
        int len=snprintf(path,sizeof path,"%s/thermal_zone%u/type",root,id);
        if(len<0 || (size_t)len>=sizeof path || temp_string(path,buf,sizeof buf)) continue;
        size_t end=strcspn(buf,"\r\n");
        if(buf[end] && strcmp(buf+end,"\n") && strcmp(buf+end,"\r\n")) continue;
        buf[end]=0;
        if(strcasecmp(buf,"body") && strcasecmp(buf,"body_temp") && strcasecmp(buf,"cab_temp")) continue;
        snprintf(path,sizeof path,"%s/thermal_zone%u/temp",root,id);
        if(!temp_string(path,buf,sizeof buf) && parse_temp(buf,mc)) { found=1; break; }
    }
    closedir(dir);
    return found;
}
