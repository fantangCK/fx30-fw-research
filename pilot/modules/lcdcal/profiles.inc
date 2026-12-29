// SPDX-License-Identifier: GPL-3.0-only
/* Read the desktop editor's {"version":1,"lcd":[...]} format. Only explicit
 * saves write one slot. Never overwrite unreadable or externally edited data. */
static const char *const paths[]={"lcd_a.json","lcd_b.json","lcd_c.json"};
enum { BAD, MISSING, PRESENT };
typedef struct { int saved[PARAMS], edit[PARAMS], state; } Profile;
static Profile profiles[3];
static const PilotFileApi *files;
static int token(const char **p,const char *s)
{
    *p+=strspn(*p," \r\t\n");
    size_t n=strlen(s);
    if(strncmp(*p,s,n)) return 0;
    *p+=n;
    return 1;
}
static int parse_profile(const char *p,int *v)
{
    if(!token(&p,"{") || !token(&p,"\"version\"") || !token(&p,":") || !token(&p,"1") ||
       !token(&p,",") || !token(&p,"\"lcd\"") || !token(&p,":") || !token(&p,"[")) return 0;
    for(int i=0;i<PARAMS;i++) {
        if(i && !token(&p,",")) return 0;
        p+=strspn(p," \t\r\n");
        int neg=*p=='-'; p+=neg;
        if(*p<'0' || *p>'7') return 0;
        v[i]=(*p++-'0')*(neg?-1:1);
    }
    return token(&p,"]") && token(&p,"}") && !p[strspn(p," \r\t\n")];
}
static int read_profile(int slot,int *out)
{
    char buf[161]; size_t n=0;
    if(!files || files->struct_size<offsetof(PilotFileApi,write_bytes) || !files->read_bytes) return BAD;
    PilotStatus rc=files->read_bytes(files,paths[slot],buf,sizeof buf,&n);
    if(rc==PILOT_STATUS_NOT_FOUND) return MISSING;
    if(rc || !n || n>=sizeof buf || memchr(buf,0,n)) return BAD;
    buf[n]=0;
    return parse_profile(buf,out)?PRESENT:BAD;
}
static int load_profile(int slot)
{
    Profile next={0};
    next.state=read_profile(slot,next.saved);
    if(next.state==BAD) { profiles[slot].state=BAD; return 0; }
    memcpy(next.edit,next.saved,sizeof next.edit);
    profiles[slot]=next;
    return 1;
}
static int save_profile(int slot)
{
    Profile *p=profiles+slot;
    int check[PARAMS]={0};
    if(!p->state || !files || files->struct_size<offsetof(PilotFileApi,append_bytes) ||
       !files->write_bytes || read_profile(slot,check)!=p->state ||
       memcmp(check,p->saved,sizeof check)) return 0;
    const int *v=p->edit;
    char buf[96];
    int len=snprintf(buf,sizeof buf,"{\"version\":1,\"lcd\":[%d,%d,%d,%d,%d,%d,%d,%d]}\n",
                     v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7]);
    if(len<=0 || (size_t)len>=sizeof buf || files->write_bytes(files,paths[slot],buf,len) ||
       read_profile(slot,check)!=PRESENT || memcmp(check,v,sizeof check)) {
        p->state=BAD;
        return 0;
    }
    memcpy(p->saved,v,sizeof check); p->state=PRESENT;
    return 1;
}
