#pragma once
#include <stdint.h>
#include <string.h>
#include "../vulkan/texture_memory_defaults.h"
static inline int fp_c3_world_color_path(const char *path) {
    char p[272]; unsigned n=0;
    if(!path)return 0;
    while(path[n]&&path[n]!='|'&&n<sizeof(p)-1) {
        unsigned char c=(unsigned char)path[n];
        p[n]=c=='\\'?'/':c>='A'&&c<='Z'?(char)(c+32):(char)c; ++n;
    }
    if(n==sizeof(p)-1)return 0;
    p[n]=0;
    const char *name=p;
    if(!strncmp(name,"graphics/",9))name+=9;
    const char *roots[]={"environment/","buildings/","characters/","resources/","citydetail/","trees/","world/"};
    int world=0;
    for(unsigned i=0;i<sizeof(roots)/sizeof(*roots);++i)
        if(!strncmp(name,roots[i],strlen(roots[i])))world=1;
    if(!world)return 0;
    /* Numerical maps must keep their authored texel grid. Protect nested UI/font paths too. */
    const char *excluded[]={"ui/","font","glyph","interface","icon","heightmap",".hm.","lookup","_lut","_sdf","gradient","density","lightmap","heatzone","snowmelt","snow_melt","heat_zone","materialblend","materiallayer"};
    for(unsigned i=0;i<sizeof(excluded)/sizeof(*excluded);++i)
        if(strstr(name,excluded[i]))return 0;
    return 1;
}
static inline uint32_t fp_c3_world_skip(const char *path,const uint32_t header[4],uint32_t original,unsigned edge) {
    if(!header||!edge||!fp_c3_world_color_path(path))return original;
    uint32_t fmt=header[2],mips=header[3]&255u;
    if(fmt!=0x31545844u&&fmt!=0x33545844u&&fmt!=0x35545844u&&fmt!=0x36545341u&&fmt!=0x34545341u&&fmt!=0x32435445u&&fmt!=0x41435445u)return original;
    if(mips<2||mips>16||original>=mips)return original;
    uint32_t big=header[0]>header[1]?header[0]:header[1],skip=original;
    while(skip+1<mips&&(big>>skip)>edge)++skip;
    return skip;
}
