/* Offline replay only. stdin: complete little-endian RGGB grid; stdout: PPM
 * (Luma, Parade / Wave, Histogram). Use a binary-safe shell for redirection. */
#include <stdio.h>
#include "../modules/monitor/opd_panel.h"

int main(int argc,char **argv)
{
    enum { W=PILOT_OPD_WIDTH, H=PILOT_OPD_HEIGHT };
    static uint16_t panels[4][PILOT_OPD_PIXELS];
    uint8_t grid[44*32*8+1];
    PilotMeterScope scope;
    if(argc!=3 || (strcmp(argv[1],"44x30") && strcmp(argv[1],"44x32") && strcmp(argv[1],"48x26")) ||
       (strcmp(argv[2],"709") && strcmp(argv[2],"slog3"))) {
        fprintf(stderr,"usage: opd_preview 44x30|44x32|48x26 709|slog3 < grid.bin > scopes.ppm\n");
        return 2;
    }
    int wide=!strcmp(argv[1],"48x26");
    size_t n=fread(grid,1,sizeof grid,stdin);
    if(ferror(stdin) || !pilot_meter_scope(grid,n,wide?48:44,wide?26:!strcmp(argv[1],"44x30")?30:32,
       !strcmp(argv[2],"709")?METER_709:METER_SLOG3,&scope)) {
        fprintf(stderr,"Invalid grid for requested geometry\n");
        return 1;
    }
    for(unsigned i=0;i<4;i++) opd_panel(&scope,OPD_LUMA+i,panels[i]);
    printf("P6\n%d %d\n255\n",2*W,2*H);
    for(unsigned y=0;y<2*H;y++) for(unsigned x=0;x<2*W;x++) {
        unsigned p=panels[2*(y/H)+x/W][(y%H)*W+x%W];
        for(int shift=12;shift>=4;shift-=4)
            putchar(((p>>shift)&15)*17*(p&15)/15);
    }
    return fflush(stdout)!=0 || ferror(stdout);
}
