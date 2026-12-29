// SPDX-License-Identifier: GPL-3.0-only
#define _GNU_SOURCE
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../rawvideo/pilot_rawvideo.c"

static int mode;
int pilot_videomodel_mode(void) { return mode; }
static PilotUiOption *row;
PilotStatus pilot_ui_register_options_v1(const char *name,PilotUiOption *opts,size_t n)
{
    assert(!strcmp(name,"pilot_rawvideo.so") && n==1);
    row=opts;
    return PILOT_STATUS_OK;
}
static int push(uint64_t id, uint64_t seq, uint64_t us, unsigned flags,
                const uint16_t *data, size_t bytes)
{
    FxRawFrame f={.seq=seq,.time_us=us,.flags=flags,.pixels=data,.bytes=bytes};
    return pilot_rawvideo_frame_v1(id,&f);
}
int main(int argc,char **argv)
{
    char tmp[]="/tmp/fx-rawvideo.XXXXXX";
    char *path=argc>1?argv[1]:mkdtemp(tmp);
    assert(path);
    int dir=open(path,O_RDONLY|O_DIRECTORY);
    assert(dir>=0);
    const unsigned safe=FX_RV_REQUIRED;
    FxRawFormat fmt={.width=64,.height=64,.stride=66,.black=64,.white=4095,
        .fps_num=24000,.fps_den=1001,.cfa={0,1,1,2},
        .xyz_to_camera={10000,0,0,0,10000,0,0,0,10000},.neutral={1,1,1}};
    uint16_t pixels[64*66];
    for(unsigned i=0;i<64*66;i++) pixels[i]=i%66>=64?65535:(i/66)*64+i%66;
    PilotApi api={.abi_version=PILOT_ABI_VERSION,.struct_size=sizeof api};
    assert(pilot_module_init(NULL)==PILOT_STATUS_INVALID_ARGUMENT);
    assert(!pilot_module_init(&api) && row);
    row->on_change(row,NULL); assert(strstr(row->action_text,"No source"));
    assert(!pilot_rawvideo_begin_v1(-1,1,&fmt,safe));
    assert(!pilot_rawvideo_begin_v1(dir,1,&fmt,safe ^ FX_RV_STORAGE));
    for(mode=-1;mode<=3;mode++) if(mode) assert(!pilot_rawvideo_begin_v1(dir,1,&fmt,safe));
    mode=0;
    FxRawFormat bad=fmt; bad.width=63; assert(!pilot_rawvideo_begin_v1(dir,1,&bad,safe));
    bad=fmt; bad.cfa[0]=1; assert(!pilot_rawvideo_begin_v1(dir,1,&bad,safe));
    bad=fmt; bad.stride=63; assert(!pilot_rawvideo_begin_v1(dir,1,&bad,safe));
    bad=fmt; bad.xyz_to_camera[0]=0; assert(!pilot_rawvideo_begin_v1(dir,1,&bad,safe));
    uint64_t id=pilot_rawvideo_begin_v1(dir,1,&fmt,safe);
    assert(id && !pilot_rawvideo_begin_v1(dir,2,&fmt,safe));
    assert(!push(id+1,98,10,safe,pixels,sizeof pixels));
    assert(push(id,98,10,safe,pixels,sizeof pixels));
    assert(push(id,99,41718,safe,pixels,sizeof pixels));
    assert(!push(id,101,83427,safe,pixels,sizeof pixels));
    assert(!pilot_rawvideo_end_v1(id));
    assert(!pilot_rawvideo_begin_v1(dir,1,&fmt,safe)); // never reuse a clip
    unsigned char data[4096+6144];
    int fd=openat(dir,"C0000001/F0000001.DNG",O_RDONLY);
    assert(fd>=0 && read(fd,data,sizeof data)==(ssize_t)sizeof data && !read(fd,data,1));
    close(fd);
    assert(!memcmp(data,"II*\0\10\0\0\0",8));
    for(unsigned n=0;n<4096;n+=2) {
        unsigned char *p=data+4096+3*n/2;
        assert(((unsigned)p[0]*16+(p[1]>>4))==n);
        assert(((p[1]&15u)*256+p[2])==n+1);
    }
    assert(faccessat(dir,"C0000001/F0000003.DNG",F_OK,0)<0);
    for(unsigned i=2;i<=8;i++) {
        uint64_t s=pilot_rawvideo_begin_v1(dir,i,&fmt,safe);
        assert(s && s!=id && !pilot_rawvideo_end_v1(id));
        if(i==2) { assert(push(s,1,1,safe,pixels,sizeof pixels)); assert(pilot_rawvideo_end_v1(s)); }
        if(i==3) { mode=1; assert(!push(s,1,1,safe,pixels,sizeof pixels)); mode=0; }
        if(i==4) assert(!push(s,1,1,safe,pixels,sizeof pixels-6));
        if(i==5) { pixels[0]=4096; assert(!push(s,1,1,safe,pixels,sizeof pixels)); pixels[0]=0; }
        if(i==6) assert(!push(s,1,1,0,pixels,sizeof pixels));
        if(i==7) { assert(push(s,1,100,safe,pixels,sizeof pixels)); assert(!push(s,2,100,safe,pixels,sizeof pixels)); }
        if(i==8) {
            fd=openat(dir,"C0000008/F0000001.DNG",O_CREAT|O_EXCL|O_WRONLY,0600);
            assert(fd>=0 && write(fd,"x",1)==1);close(fd);
            assert(!push(s,1,1,safe,pixels,sizeof pixels));
            fd=openat(dir,"C0000008/F0000001.DNG",O_RDONLY);
            assert(fd>=0 && read(fd,data,2)==1 && data[0]=='x');close(fd);
        }
        assert(!pilot_rawvideo_end_v1(s));
    }
    assert(faccessat(dir,"C0000005/F0000001.DNG",F_OK,0)<0);
    /* Two full 48 KiB batches followed by a partial tail. An invalid last
     * sample fails after the first batches hit disk, not during preflight. */
    static uint16_t big[258*256];
    fmt.width=fmt.stride=258; fmt.height=256;
    for(unsigned i=0;i<258*256;i++) big[i]=i&4095;
    id=pilot_rawvideo_begin_v1(dir,9,&fmt,safe);
    assert(id && push(id,1,10,safe,big,sizeof big));
    fd=openat(dir,"C0000009/F0000001.DNG",O_RDONLY);
    assert(fd>=0 && lseek(fd,0,SEEK_END)==4096+258*256*3/2);
    assert(lseek(fd,-3,SEEK_END)>0 && read(fd,data,3)==3);
    assert(data[0]==0x1f && data[1]==0xe1 && data[2]==0xff);
    close(fd);
    big[258*256-1]=4096;
    assert(!push(id,2,20,safe,big,sizeof big));
    assert(faccessat(dir,"C0000009/F0000002.DNG",F_OK,0)<0);
    assert(!faccessat(dir,"C0000009/F0000001.DNG",F_OK,0));
    assert(!pilot_rawvideo_end_v1(id));
    if(argc==1) {
        for(unsigned i=1;i<=9;i++) {
            char name[48];
            for(unsigned j=1;j<=2;j++) {
                snprintf(name,sizeof name,"C%07u/F%07u.DNG",i,j);
                unlinkat(dir,name,0);
            }
            snprintf(name,sizeof name,"C%07u",i);
            assert(!unlinkat(dir,name,AT_REMOVEDIR));
        }
        assert(!rmdir(path));
    }
    close(dir);
    puts("OK: RAW Video DNG12, interlocks, sequence, padding, clipping and collision guards");
}
