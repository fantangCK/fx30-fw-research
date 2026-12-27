#define FX30_LOG_LINK
#define LOG_LINK_HOST_TEST
#include "../checks/pilot_checks.c"
#include <assert.h>
int pilot_raw_status_v1(void) { return 43; }
static int open_mock(const char *path,void **f,int mode) {
    assert(mode==1);
    if (strcmp(path,"A:/pilot/log.txt")) return -1;
    *f=tmpfile(); assert(*f);
    for(int i=0;i<9000;i++) fputc('a',*f);
    fputs("END-OF-LOG",*f);return 0;
}
static int seek_mock(void *f,int64_t off,int whence,int64_t *pos) {
    int rc=fseek(f,off,whence);*pos=ftell(f);return rc;
}
static int read_mock(void *f,void *out,size_t n) { return fread(out,1,n,f); }
static int close_mock(void *f) { return fclose(f); }
int main(int argc,char **argv) {
    assert(argc==2);fs.drive='A';fs.open=open_mock;fs.seek=seek_mock;fs.read=read_mock;fs.close=close_mock;
    last_slot=63;
    for(int i=0;i<3;i++) {
        char cfg[4096]={0};FILE *f=fopen(argv[1],"rb");assert(f);
        assert(fread(cfg,1,sizeof cfg-1,f)>0);fclose(f);
        if(i) {char *p=i==1 ? strchr(cfg,'\n')+1 : strstr(cfg,"sha256//")+8; *p=*p=='a'?'b':'a';}
        CURL *c=curl_easy_init();struct curl_slist *headers=NULL;
        assert(c && configure(c,cfg,&headers));int rc=send_once(c);
        fprintf(stderr,"test %d rc=%d\n",i,rc);assert(rc==(i==0?1:i==1?0:-90));
        curl_easy_cleanup(c);curl_slist_free_all(headers);
    }
}
