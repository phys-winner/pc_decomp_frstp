#include "temperature_ui.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

int64_t g_image_delta;
static unsigned calls;
static unsigned char tree[8][0x280],unrelated[0x280];
static uint64_t target;
static struct {uint64_t node;float vector[4];} queued[128];
static unsigned queue_count;
static unsigned backing_calls,state_calls,gather_calls;
static float backing_bounds[4],backing_color[4],test_aspect=16.f/9.f,parent_alpha=.1f;
float frostpunk_display_aspect(void){return test_aspect;}
#ifdef FP_TEMPERATURE_REAL_RECT
#include "temperature_rect_original.inc"
#endif
static void capture_quad(const float *vertices,const float *color){
    backing_bounds[0]=backing_bounds[1]=INFINITY;backing_bounds[2]=backing_bounds[3]=-INFINITY;
    for(unsigned i=0;i<4;++i){
        backing_bounds[0]=fminf(backing_bounds[0],vertices[i*4]);backing_bounds[1]=fminf(backing_bounds[1],vertices[i*4+1]);
        backing_bounds[2]=fmaxf(backing_bounds[2],vertices[i*4]);backing_bounds[3]=fmaxf(backing_bounds[3],vertices[i*4+1]);
    }
    memcpy(backing_color,color,16);++backing_calls;
}
/* Native UI batches store a unit-quad transform, not four position vectors. */
static void capture_matrix(const float *matrix,const float *color){
    float vertices[16];
    for(unsigned i=0;i<4;++i)for(unsigned k=0;k<4;++k)
        vertices[i*4+k]=matrix[12+k]+(i==1||i==2?matrix[k]:0)+(i>=2?matrix[4+k]:0);
    capture_quad(vertices,color);
}
void dispatch(CPU *cpu,uint64_t address){
    if(address==UINT64_C(0x140F9CFE0)){
#ifdef FP_TEMPERATURE_REAL_RECT
        L_000140F9CFE0(cpu);return;
#else
        float vertices[16]={0};float width=rdss(cpu->rcx+0x100),height=rdss(cpu->rcx+0x104);
        const float *matrix=(const float*)(uintptr_t)cpu->rdx;
        for(unsigned i=0;i<4;++i)for(unsigned k=0;k<4;++k)
            vertices[4*i+k]=matrix[12+k]+(i==1||i==2?width:0)*matrix[k]+(i>=2?height:0)*matrix[4+k];
        assert(rd32(cpu->rcx+0x48)==1);capture_quad(vertices,(const float*)(uintptr_t)cpu->r8);
        assert(pop64(cpu)==UINT64_C(0xe5ee0010));return;
#endif
    }
    if(address==UINT64_C(0x140F72720)){
        assert(pop64(cpu)==UINT64_C(0x140F9D1D6)&&cpu->rdx==1&&cpu->r8==0);++state_calls;return;
    }
    if(address==UINT64_C(0x140F72640)){
        assert(pop64(cpu)==UINT64_C(0x140F9D209)&&cpu->r9==0);
        capture_matrix((const float*)(uintptr_t)cpu->rdx,(const float*)(uintptr_t)cpu->r8);return;
    }
    assert((cpu->rsp&15)==8&&pop64(cpu)==UINT64_C(0xe5ee0010));
    if(address==UINT64_C(0x140EC3FD0)){
        assert(queue_count<128);queued[queue_count].node=cpu->rcx;
        memcpy(queued[queue_count++].vector,(void*)(uintptr_t)cpu->rdx,16);
    } else {
        assert(cpu->r8==0&&(cpu->rdx==2||cpu->rdx==UINT32_C(0x80000000)));
        uint32_t bits=rd32(cpu->rcx+0x1e0);
        if(address==UINT64_C(0x140EBE470))bits&=~(uint32_t)cpu->rdx;
        else {assert(address==UINT64_C(0x140EC0F60));bits|=(uint32_t)cpu->rdx;}
        wr32(cpu->rcx+0x1e0,bits);
    }
    ++calls;
}
static void setup(void){
    static const char *const names[]={"","FRAME","HUD","TOP","EXT_RESOURCES_PANEL","ANI","TEMPERATURE_OVERLAY_BUTTON","freeze_ball_blur"};
    memset(tree,0,sizeof(tree));memset(unrelated,0,sizeof(unrelated));
    for(unsigned i=0;i<8;++i){
        wr64((uintptr_t)tree[i]+0x1d8,(uintptr_t)names[i]);
        wr32((uintptr_t)tree[i]+0x1e0,UINT32_C(0x84100200));
        if(i<7)wr64((uintptr_t)tree[i]+0x220,(uintptr_t)tree[i+1]);
    }
    target=(uintptr_t)tree[7];wr64(target,GVA(UINT64_C(0x141DA2AA8)));
    wr64((uintptr_t)unrelated+0x1d8,(uintptr_t)"freeze_ball_blur");
    wr64((uintptr_t)unrelated,GVA(UINT64_C(0x141DA2AA8)));wr32((uintptr_t)unrelated+0x1e0,UINT32_C(0x84100200));
    wr64((uintptr_t)tree[0]+0x220,(uintptr_t)unrelated);wr64((uintptr_t)unrelated+0x240,(uintptr_t)tree[1]);
}
static _Alignas(16) unsigned char hud[20][0x600];
static uint64_t h(unsigned i){return (uintptr_t)hud[i];}
static void append(unsigned parent,unsigned node,const char *name,uint64_t type){
    wr64(h(node),GVA(type));wr64(h(node)+0x1d8,(uintptr_t)name);wr64(h(node)+0x230,h(parent));
    wr32(h(node)+0x1e4,1000+node);
    for(unsigned i=0;i<4;++i)wrss(h(node)+0x120+i*4,1);
    uint64_t previous=rd64(h(parent)+0x220);
    if(!previous)wr64(h(parent)+0x220,h(node));
    else {while(rd64(previous+0x240))previous=rd64(previous+0x240);wr64(previous+0x240,h(node));}
}
static void hud_setup(void){
    memset(hud,0,sizeof(hud));queue_count=0;
    append(0,1,"FRAME",0x141D78A60);append(1,2,"HUD",0x141D78A60);
    append(2,3,"TOP",0x141D78A60);append(3,4,"EXT_RESOURCES_PANEL",0x141D78A60);
    append(4,5,"ANI",0x141D78A60);append(5,6,"TEMPERATURE_OVERLAY_BUTTON",0x141D79F78);
    append(6,7,"freeze_ball_blur",0x141DA2AA8);append(7,8,"blur_texture",0x141DA2AA8);
    append(5,9,"EXT_TEMPERATURE_OVERLAY_PANEL",0x141D78A60);append(5,10,"main_panel",0x141D78A60);
    append(10,11,"EXT_TEMPERATURE_PANEL",0x141D78A60);append(11,12,"Background",0x141DA2AA8);
    append(12,13,"OUTSIDE_TEMPERATURE",0x141D78A60);append(13,14,"centering_temperature element",0x141D78A60);
    append(14,15,"OUTSIDE_VALUE",0x141DED7D8);append(14,16,"under_text_shadow",0x141DA2AA8);
    append(10,17,"Background_DAY",0x141D78A60);append(17,18,"background_blur",0x141DA2AA8);
    append(17,19,"background",0x141DA2AA8);
    wrss(h(5)+0xc4,-29);wrss(h(9)+0xc0,46);wrss(h(9)+0xc4,48);
    wrss(h(16)+0xc0,31);wrss(h(16)+0xc4,166);
}
static void original_position(CPU *cpu){
    memcpy((void*)(uintptr_t)(cpu->rcx+0xc0),(const void*)(uintptr_t)cpu->rdx,16);
    cpu->rip=pop64(cpu);
}
static void late_position(CPU *caller,unsigned index,float y,float expected,int handled){
    _Alignas(16) float vector[4]={17,y,3,7},before[4];memcpy(before,vector,16);
    CPU cpu=*caller;cpu.rcx=h(index);cpu.rdx=(uintptr_t)vector;push64(&cpu,UINT64_C(0xe5ee0010));
    uint64_t stack=cpu.rsp;CPU untouched=cpu;
    int result=fp_temperature_ui_position(&cpu,original_position);assert(result==handled);
    assert(!memcmp(vector,before,16));
    if(result){assert(cpu.rdx==(uintptr_t)vector&&cpu.rsp==stack+8&&cpu.rip==UINT64_C(0xe5ee0010));
        assert(rdss(h(index)+0xc4)==expected&&rdss(h(index)+0xc0)==17&&rdss(h(index)+0xc8)==3&&rdss(h(index)+0xcc)==7);}
    else assert(!memcmp(&cpu,&untouched,sizeof(cpu)));
}
static void check_hud(CPU *caller,int baseline){
    hud_setup();CPU cpu=*caller;cpu.rcx=h(0);CPU saved=cpu;unsigned count=calls;
    fp_temperature_ui_before(&cpu);assert(!memcmp(&cpu,&saved,sizeof(cpu)));
    if(baseline){assert(calls==count&&queue_count==0);late_position(caller,5,-29,-29,0);late_position(caller,9,48,48,0);return;}
    assert(rd32(h(8)+0x1e0)&2);
#ifndef __ANDROID__
    const char *blur=getenv("debug.fp.temperature_ui_blur");
    assert(!!(rd32(h(18)+0x1e0)&2)==!(blur&&blur[0]=='1'));
#else
    assert(rd32(h(18)+0x1e0)&2);
#endif
    assert(!(rd32(h(19)+0x1e0)&2));
    assert(!(rd32(h(6)+0x1e0)&2));assert(rd32(h(15)+0x1e0)&2);
    /* The native position setter queues commands: later animation callbacks
     * must also pass the clamp, even when they run after this queue drains. */
    assert(rdss(h(5)+0xc4)==-29);
    for(unsigned i=0;i<queue_count;++i){
        CPU q=*caller;q.rcx=queued[i].node;q.rdx=(uintptr_t)queued[i].vector;push64(&q,UINT64_C(0xe5ee0010));
        if(!fp_temperature_ui_position(&q,original_position))original_position(&q);
    }
    assert(rdss(h(5)+0xc4)==0&&rdss(h(9)+0xc4)==64);
    const float values[]={-200,-29,-28.5f,-.01f,0,4,NAN};
    for(unsigned i=0;i<sizeof(values)/sizeof(*values);++i)late_position(caller,5,values[i],0,1);
    late_position(caller,9,48,64,1);late_position(caller,10,-29,-29,0);
    wr32(h(9)+0x1e0,2);queue_count=0;fp_temperature_ui_before(&cpu);
    assert(!(rd32(h(15)+0x1e0)&2));
    for(unsigned i=0;i<sizeof(values)/sizeof(*values);++i)
        late_position(caller,5,values[i],isfinite(values[i])&&values[i]>0?values[i]:0,1);
    wr64(h(4)+0x1d8,(uintptr_t)"OTHER_PANEL");late_position(caller,5,-29,-29,0);
    wr64(h(4)+0x1d8,(uintptr_t)"EXT_RESOURCES_PANEL");wr64(h(5)+0x230,0);late_position(caller,5,-29,-29,0);
    /* No stale pointer/id registry: newly created HUD is handled immediately. */
    hud_setup();late_position(caller,5,-29,0,1);
}
static CPU gather_expected;
static void original_gather(CPU *cpu){
    assert(!memcmp(cpu,&gather_expected,sizeof(*cpu)));++gather_calls;cpu->rip=pop64(cpu);
}
static void gather(CPU *caller,unsigned expected){
    _Alignas(16) float identity[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1},color[4]={1,1,1,.1f};
    color[3]=parent_alpha;
    float saved_matrix[16];memcpy(saved_matrix,identity,64);CPU c=*caller;c.rcx=h(1);c.rdx=(uintptr_t)identity;c.r8=(uintptr_t)color;
    push64(&c,UINT64_C(0xe5ee0010));gather_expected=c;unsigned count=backing_calls,originals=gather_calls;
    fp_temperature_ui_gather(&c,original_gather);
    assert(backing_calls==count+expected&&gather_calls==originals+1&&c.rsp==gather_expected.rsp+8);
    assert(!memcmp(identity,saved_matrix,64));
    if(expected){assert(backing_color[0]==.015f&&backing_color[1]==.020f&&backing_color[2]==.025f&&backing_color[3]==1);}
}
static void check_gather(CPU *caller,int baseline){
    unsigned char *image=calloc(1,0x3000000);assert(image);int64_t previous_delta=g_image_delta;
    g_image_delta=(intptr_t)image-INT64_C(0x140000000);
#ifdef FP_TEMPERATURE_REAL_RECT
#include "temperature_rect_constants.inc"
#endif
    hud_setup();
    for(unsigned i=1;i<20;++i){wr64(h(i)+0x158,rd64(h(i)+0x220));wr64(h(i)+0x178,rd64(h(i)+0x240));}
    const char *band=getenv("debug.fp.temperature_band");unsigned enabled=!baseline&&(!band||band[0]!='0');
    test_aspect=2424.f/1080.f;
    for(unsigned scale=100;scale<=200;scale+=50){
        float height=72000.f/scale,width=128000.f/scale;
        wrss(GVA(0x142980E60),width);wrss(GVA(0x142980E64),height);gather(caller,enabled);
        if(enabled){
            float pixel_scale=1080/height,margin=(height*test_aspect-width)*.5f;
            if(fabsf((backing_bounds[2]+margin)*pixel_scale-2424)>=.01f)
                fprintf(stderr,"backing scale=%u bounds=%f,%f,%f,%f margin=%f\n",scale,backing_bounds[0],backing_bounds[1],backing_bounds[2],backing_bounds[3],margin);
            assert(fabsf(backing_bounds[0]+margin)<.001f&&backing_bounds[1]==0);
            assert(fabsf((backing_bounds[2]+margin)*pixel_scale-2424)<.01f);
            assert(fabsf(backing_bounds[3]*pixel_scale-220)<.01f);
        }
    }
    wr32(h(9)+0x30,2);gather(caller,0); /* normal mode */
    wr32(h(9)+0x1e0,2);wr32(h(9)+0x30,0);gather(caller,enabled); /* render snapshot wins */
    for(unsigned i=1;i<=5;++i){wr32(h(i)+0x30,2);gather(caller,0);wr32(h(i)+0x30,0);} /* hide/photo/menu */
    for(unsigned i=1;i<=5;++i){wrss(h(i)+0x12c,0);gather(caller,0);wrss(h(i)+0x12c,1);} /* alpha-only Hide UI */
    parent_alpha=0;gather(caller,0);parent_alpha=.1f;
    wr64(h(1)+0x1d8,(uintptr_t)"OTHER_FRAME");gather(caller,0);wr64(h(1)+0x1d8,(uintptr_t)"FRAME");
    wr64(h(1)+0x158,0);gather(caller,0);wr64(h(1)+0x158,h(2));
    test_aspect=16.f/9.f;gather(caller,enabled);
    if(enabled)assert(fabsf(backing_bounds[0])<.001f&&fabsf(backing_bounds[2]-640)<.001f);
    wrss(GVA(0x142980E64),0);gather(caller,0);
#ifdef FP_TEMPERATURE_REAL_RECT
    assert(state_calls==backing_calls);
#endif
    g_image_delta=previous_delta;free(image);
}
int main(int argc,char **argv){
    _Alignas(16) unsigned char stack[4096];memset(stack,0,sizeof(stack));
    CPU cpu={0};memset(&cpu,0x5a,sizeof(cpu));cpu.rsp=(uintptr_t)stack+sizeof(stack)-32;cpu.rcx=(uintptr_t)tree[0];
    int baseline=argc==2&&!strcmp(argv[1],"--baseline");
    if(argc>2||(argc==2&&!baseline&&strcmp(argv[1],"--t35")))return 2;
#ifndef __ANDROID__
    if(baseline){
#ifdef _WIN32
        assert(_putenv_s("debug.fp.temperature_backdrop","1")==0);
#else
        assert(setenv("debug.fp.temperature_backdrop","1",1)==0);
#endif
    }
#endif
    if(baseline){check_hud(&cpu,1);check_gather(&cpu,1);puts("{\"success\":true,\"temperature_baseline\":true}");return 0;}
    unsigned char saved_tree[sizeof(tree)],saved_other[sizeof(unrelated)];
    for(unsigned cycle=0;cycle<1024;++cycle){
        setup();g_image_delta=cycle&1?INT64_C(0x100000000):0;wr64(target,GVA(UINT64_C(0x141DA2AA8)));
        memcpy(saved_tree,tree,sizeof(tree));memcpy(saved_other,unrelated,sizeof(unrelated));CPU before=cpu;unsigned count=calls;
        fp_temperature_ui_before(&cpu);assert(calls==count+1&&!memcmp(&before,&cpu,sizeof(cpu)));
        wr32((uintptr_t)saved_tree+7*sizeof(tree[0])+0x1e0,UINT32_C(0x04100200));
        assert(!memcmp(saved_tree,tree,sizeof(tree))&&!memcmp(saved_other,unrelated,sizeof(unrelated)));
        fp_temperature_ui_before(&cpu);assert(calls==count+1);
    }
    unsigned negatives=0;
    for(unsigned missing=0;missing<7;++missing){setup();wr64((uintptr_t)tree[missing]+0x220,0);unsigned count=calls;fp_temperature_ui_before(&cpu);assert(calls==count);++negatives;}
    setup();wr64(target,GVA(UINT64_C(0x141D78A60)));unsigned count=calls;fp_temperature_ui_before(&cpu);assert(calls==count);++negatives;
    setup();wr64(target+0x1d8,(uintptr_t)"temperature_background");fp_temperature_ui_before(&cpu);assert(calls==count);++negatives;
    setup();wr64(target+0x1d8,0);fp_temperature_ui_before(&cpu);assert(calls==count);++negatives;
    setup();wr64((uintptr_t)tree[1]+0x1d8,(uintptr_t)"other");wr64((uintptr_t)tree[1]+0x240,(uintptr_t)tree[1]);fp_temperature_ui_before(&cpu);assert(calls==count);++negatives;
    cpu.rcx=0;fp_temperature_ui_before(&cpu);assert(calls==count);++negatives;
    check_hud(&cpu,0);
    check_gather(&cpu,0);
    printf("{\"success\":true,\"temperature_cycles\":1024,\"negative_controls\":%u,\"other_ui_unchanged\":true,\"guest_cpu_preserved\":true,\"no_repeated_commands\":true,\"temperature_band_bounds_and_gates\":true}\n",negatives);
}
