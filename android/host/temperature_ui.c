#include "temperature_ui.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
#ifdef __ANDROID__
#include <errno.h>
#include <stdio.h>
#include <stdatomic.h>
#include <sys/system_properties.h>
#endif

static uint64_t child(uint64_t parent,const char *name){
    if(!parent)return 0;
    unsigned count=0;
    for(uint64_t node=rd64(parent+0x220);node&&count++<512;node=rd64(node+0x240)){
        const char *actual=(const char*)(uintptr_t)rd64(node+0x1d8);
        if(actual&&!strcmp(actual,name))return node;
    }
    return 0;
}

/* Q35: the PC heat-view animation slides ANI up 29 authored units. The phone
 * layout already puts the resources at the screen edge, so this clips them and
 * moves the thermometer's real hit region. Keep the native button/controller,
 * but use a stationary HUD and put the heat legend underneath it.
 * debug.fp.temperature_backdrop=1 restores ALL original behaviour; =0/default
 * enables this correction (read once; restart required for either direction). */
static int keep_backdrop(void){
#ifdef __ANDROID__
    static _Atomic int cached=-1;
    int value=atomic_load_explicit(&cached,memory_order_relaxed);
    if(value<0){
        char text[PROP_VALUE_MAX]={0};int saved=errno;
        if(__system_property_get("debug.fp.temperature_backdrop",text)>0&&(text[0]=='0'||text[0]=='1'))value=text[0]=='1';
        else value=0;
        int expected=-1;
        if(atomic_compare_exchange_strong_explicit(&cached,&expected,value,memory_order_relaxed,memory_order_relaxed))
            fprintf(stderr,"FROSTPUNK_TEMPERATURE_BACKDROP mode=%s reason=%s\n",value?"original":"mitigated",
                    text[0]=='0'||text[0]=='1'?"debug.fp.temperature_backdrop":"default");
        else value=expected;
        errno=saved;
    }
    return value;
#else
    const char *value=getenv("debug.fp.temperature_backdrop");
    return value&&value[0]=='1';
#endif
}

/* Independent A/B of the remaining two top-bar blur pictures, without moving
 * the bar/legend back to the broken PC layout. Read once on Android. */
static int keep_ui_blur(void){
#ifdef __ANDROID__
    static _Atomic int cached=-1;
    int value=atomic_load_explicit(&cached,memory_order_relaxed);
    if(value<0){
        char text[PROP_VALUE_MAX]={0};int saved=errno;
        __system_property_get("debug.fp.temperature_ui_blur",text);value=text[0]=='1';
        int expected=-1;
        if(atomic_compare_exchange_strong_explicit(&cached,&expected,value,memory_order_relaxed,memory_order_relaxed))
            fprintf(stderr,"FROSTPUNK_TEMPERATURE_UI_BLUR mode=%s\n",value?"original":"excluded");
        else value=expected;
        errno=saved;
    }
    return value;
#else
    const char *value=getenv("debug.fp.temperature_ui_blur");
    return value&&value[0]=='1';
#endif
}

/* Read once on Android. This disables only the readability backing, keeping
 * the V4-verified position/legend/input fixes for an independent comparison. */
static int band_enabled(void){
#ifdef __ANDROID__
    static _Atomic int cached=-1;
    int value=atomic_load_explicit(&cached,memory_order_relaxed);
    if(value<0){
        char text[PROP_VALUE_MAX]={0};int saved=errno;
        __system_property_get("debug.fp.temperature_band",text);value=text[0]!='0';
        int expected=-1;
        if(atomic_compare_exchange_strong_explicit(&cached,&expected,value,memory_order_relaxed,memory_order_relaxed))
            fprintf(stderr,"FROSTPUNK_TEMPERATURE_BAND enabled=%d\n",value);
        else value=expected;
        errno=saved;
    }
    return value;
#else
    const char *value=getenv("debug.fp.temperature_band");
    return !value||value[0]!='0';
#endif
}

/* Render-side links/flags, unlike child()'s game-side layout tree. Gathering
 * this FRAME already has the native UI batch/channel set up, before any HUD
 * child is submitted. Do not enqueue graphics from the earlier layout hook. */
static uint64_t render_child(uint64_t parent,const char *name){
    if(!parent)return 0;
    unsigned count=0;
    for(uint64_t node=rd64(parent+0x158);node&&count++<512;node=rd64(node+0x178)){
        const char *actual=(const char*)(uintptr_t)rd64(node+0x1d8);
        float alpha=rdss(node+0x12c);
        if(actual&&!strcmp(actual,name)&&!(rd32(node+0x30)&2)&&isfinite(alpha)&&alpha>0)return node;
    }
    return 0;
}

#ifdef _MSC_VER
extern float frostpunk_display_aspect(void);
#else
extern float frostpunk_display_aspect(void) __attribute__((weak));
#endif
void fp_temperature_ui_gather(CPU *cpu,void (*original)(CPU*)){
    uint64_t frame=cpu->rcx;
    const char *name=frame?(const char*)(uintptr_t)rd64(frame+0x1d8):NULL;
    /* This path is hot for all UI nodes: reject their names before properties
     * or a tree walk. The complete kill switch also disables this draw. */
    if(name&&!strcmp(name,"FRAME")&&rd64(frame)==GVA(0x141D78A60)&&!(rd32(frame+0x30)&2)
       &&rdss(frame+0x12c)>0&&cpu->r8&&rdss(cpu->r8+12)>0
       &&!keep_backdrop()&&band_enabled()){
        uint64_t node=frame;
        static const char *const path[]={"HUD","TOP","EXT_RESOURCES_PANEL","ANI","EXT_TEMPERATURE_OVERLAY_PANEL"};
        for(unsigned i=0;i<sizeof(path)/sizeof(*path);++i)node=render_child(node,path[i]);
        if(node&&cpu->rdx){
            float width=rdss(GVA(0x142980E60)),height=rdss(GVA(0x142980E64));
            float aspect=frostpunk_display_aspect?frostpunk_display_aspect():width/height;
            float visible=fmaxf(width,height*aspect);
            if(isfinite(width)&&isfinite(height)&&isfinite(aspect)&&isfinite(visible)&&width>0&&height>0&&aspect>0&&visible>0){
                _Alignas(16) unsigned char rectangle[0x110]={0};
                _Alignas(16) float matrix[16],color[4]={.015f,.020f,.025f,1};
                memcpy(matrix,(const void*)(uintptr_t)cpu->rdx,sizeof(matrix));
                float left=(width-visible)*.5f;
                for(unsigned i=0;i<4;++i)matrix[12+i]+=left*matrix[i];
                wr32((uintptr_t)rectangle+0x48,1); /* native default alpha blend; alpha=1 is opaque */
                wrss((uintptr_t)rectangle+0x100,visible);
                wrss((uintptr_t)rectangle+0x104,height*(220.f/1080.f));
                CPU draw=*cpu;draw.rsp=(draw.rsp-1024)&~UINT64_C(15);
                draw.rcx=(uintptr_t)rectangle;draw.rdx=(uintptr_t)matrix;draw.r8=(uintptr_t)color;draw.r9=0;
                push64(&draw,UINT64_C(0xe5ee0010));
                /* UINode::Render builds the native solid quad (no texture),
                 * copying its vertices/color into the current UI draw batch. */
                dispatch(&draw,UINT64_C(0x140F9CFE0));
#ifdef __ANDROID__
                static _Atomic int logged;
                if(!atomic_exchange_explicit(&logged,1,memory_order_relaxed)){
                    int saved=errno;
                    fprintf(stderr,"FROSTPUNK_TEMPERATURE_BAND_DRAW canvas=%.3fx%.3f box=%.3f,0,%.3f,%.3f alpha=1 before=FRAME\n",
                            width,height,left,visible,height*(220.f/1080.f));
                    errno=saved;
                }
#endif
            }
        }
    }
    original(cpu);
}

/* Match the live ancestor chain, never a retained pointer from a previous city.
 * SetPosition commands and animation callbacks execute after the screen's
 * before hook. Clamp at their common consumer so no negative frame is drawn. */
static int resource_ani(uint64_t node){
    static const char *const names[]={"ANI","EXT_RESOURCES_PANEL","TOP","HUD","FRAME"};
    for(unsigned i=0;i<sizeof(names)/sizeof(*names);++i){
        if(!node)return 0;
        const char *name=(const char*)(uintptr_t)rd64(node+0x1d8);
        if(!name||strcmp(name,names[i]))return 0;
        node=rd64(node+0x230);
    }
    return 1;
}

int fp_temperature_ui_position(CPU *cpu,void (*original)(CPU*)){
    if(keep_backdrop())return 0;
    uint64_t node=cpu->rcx;
    if(!node||rd64(node)!=GVA(0x141D78A60))return 0;
    int ani=resource_ani(node);
    const char *name=(const char*)(uintptr_t)rd64(node+0x1d8);
    int legend=name&&!strcmp(name,"EXT_TEMPERATURE_OVERLAY_PANEL")&&resource_ani(rd64(node+0x230));
    if(!ani&&!legend)return 0;
    float vector[4];uint64_t input=cpu->rdx;
    memcpy(vector,(const void*)(uintptr_t)input,sizeof(vector));
    if(legend)vector[1]=64;
    else {
        uint64_t overlay=child(node,"EXT_TEMPERATURE_OVERLAY_PANEL");
        int heat=overlay&&!(rd32(overlay+0x1e0)&2);
        if(heat||!isfinite(vector[1])||vector[1]<0)vector[1]=0;
    }
    cpu->rdx=(uintptr_t)vector;original(cpu);
    if(cpu->rdx==(uintptr_t)vector)cpu->rdx=input;
    return 1;
}

static void flag(CPU *cpu,uint64_t node,uint32_t mask,int set){
    if(!node||!!(rd32(node+0x1e0)&mask)==!!set)return;
    CPU command=*cpu;command.rsp=(command.rsp-512)&~UINT64_C(15);
    command.rcx=node;command.rdx=mask;command.r8=0;
    push64(&command,UINT64_C(0xe5ee0010));
    dispatch(&command,set?UINT64_C(0x140EC0F60):UINT64_C(0x140EBE470));
}

static void position(CPU *cpu,uint64_t node,float x,float y){
    if(!node||(fabsf(rdss(node+0xc0)-x)<.01f&&fabsf(rdss(node+0xc4)-y)<.01f))return;
    CPU command=*cpu;command.rsp=(command.rsp-512)&~UINT64_C(15);
    command.rcx=node;command.rdx=command.rsp+0x80;
    float vector[4]={x,y,0,1};memcpy((void*)(uintptr_t)command.rdx,vector,sizeof(vector));
    push64(&command,UINT64_C(0xe5ee0010));dispatch(&command,UINT64_C(0x140EC3FD0));
}

/* These are picture leaves inside this one resource panel, never controls.
 * Clearing the filter flag alone leaves its broad alpha frost picture visible.
 * Hide the pictures themselves; retain the native dark band and temperature X. */
static void frost(CPU *cpu,uint64_t node,unsigned depth,unsigned *budget){
    if(!node||depth>20||!*budget)return;
    --*budget;
    const char *name=(const char*)(uintptr_t)rd64(node+0x1d8);
    if(rd64(node)==GVA(0x141DA2AA8)&&name&&
       (!strcmp(name,"background_freeze_overlay")||!strcmp(name,"background_freeze_right")||
        !strcmp(name,"Blue_overlay")||!strcmp(name,"frozen_blur_for_digits")))flag(cpu,node,2,1);
    /* Exclude the two remaining blur pictures as a local composition candidate.
     * Their names do not establish their texture/material identity: the
     * independent switch above permits a clean device A/B of these draws. */
    if(rd64(node)==GVA(0x141DA2AA8)&&name&&!strcmp(name,"background_blur")&&!keep_ui_blur()){
        uint64_t parent=rd64(node+0x230);
        const char *pname=parent?(const char*)(uintptr_t)rd64(parent+0x1d8):NULL;
        if(pname&&(!strcmp(pname,"Background_DAY")||!strcmp(pname,"Background_NIGHT")))flag(cpu,node,2,1);
    }
    unsigned count=0;
    for(uint64_t next=rd64(node+0x220);next&&count++<512;next=rd64(next+0x240))
        frost(cpu,next,depth+1,budget);
}

void fp_temperature_ui_before(CPU *cpu){
    static const char *const path[]={"FRAME","HUD","TOP","EXT_RESOURCES_PANEL","ANI"};
    if(keep_backdrop())return;
    uint64_t node=cpu->rcx;
    for(unsigned i=0;i<sizeof(path)/sizeof(*path);++i){node=child(node,path[i]);if(!node)return;}
    uint64_t button=child(node,"TEMPERATURE_OVERLAY_BUTTON"),blur=child(button,"freeze_ball_blur");
    if(blur&&rd64(blur)==GVA(0x141DA2AA8)){
        flag(cpu,blur,UINT32_C(0x80000000),0);
        uint64_t picture=child(blur,"blur_texture");
        if(picture&&rd64(picture)==GVA(0x141DA2AA8))flag(cpu,picture,2,1);
    }
    if(rd64(node)!=GVA(0x141D78A60))return;
    unsigned budget=2048;frost(cpu,node,0,&budget);
    uint64_t legend=child(node,"EXT_TEMPERATURE_OVERLAY_PANEL");
    if(!legend||rd64(legend)!=GVA(0x141D78A60))return;
    /* V3: the full decoration, not just the text row, reaches y320 at y98.
     * At y64 its bottom is below y244, clear of the tutorial starting y260. */
    position(cpu,legend,rdss(legend+0xc0),64);
    int active=!(rd32(legend+0x1e0)&2);
    /* The late position hook enforces this for every queued animation write. */
    float y=rdss(node+0xc4);
    if(active||y<0)position(cpu,node,rdss(node+0xc0),0);
    uint64_t main=child(node,"main_panel"),temperature=child(main,"EXT_TEMPERATURE_PANEL");
    uint64_t outside=child(child(temperature,"Background"),"OUTSIDE_TEMPERATURE");
    uint64_t centre=child(outside,"centering_temperature element");
    uint64_t value=child(centre,"OUTSIDE_VALUE"),shadow=child(centre,"under_text_shadow");
    /* Heat mode adds a second plain-text value below the digit dial. Keep the
     * native digit display and suppress just that duplicate while active. */
    if(value&&rd64(value)==GVA(0x141DED7D8))flag(cpu,value,2,active);
    if(active&&shadow&&rd64(shadow)==GVA(0x141DA2AA8))position(cpu,shadow,31,126);
}
