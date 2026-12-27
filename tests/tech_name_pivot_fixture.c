/* A centred technology name while the engine's queue thread runs the size and pivot commands of two recipes at any
 * moment. Built together with mobile_controls_fixture.c (its main is renamed), which provides the guest side. */
#include TECH_NAME_PRODUCTION
#include <assert.h>

static uint64_t make(uint64_t type,const char *name,uint64_t parent){
    static uint32_t id=112200;uint64_t n=(uintptr_t)calloc(1,0x600);assert(n);
    wr64(n,GVA(type));wr32(n+0x1e4,id++);wr64(n+0x1d8,(uintptr_t)name);wr64(n+0x230,parent);
    if(parent){wr64(n+0x240,rd64(parent+0x220));wr64(parent+0x220,n);}
    wrss(n+0xf0,1);wrss(n+0xf4,1);wrss(n+0x100,1280);wrss(n+0x104,720);wrss(n+0x210,1280);wrss(n+0x214,720);return n;
}
/* The engine queue after ui_row_text and phone_fix_box: size, pivot, size, pivot. */
static float widths[2];static const float heights[2]={36,30};static unsigned follows;
static void run_queue(uint64_t node,unsigned from,unsigned to){
    for(unsigned i=from;i<to;++i){
        if(!(i&1)){wrss(node+0x100,widths[i/2]);wrss(node+0x104,heights[i/2]);}
        else if(follows){wrss(node+0xd0,-.5f*widths[i/2]);wrss(node+0xd4,-.5f*heights[i/2]);}
    }
}
int main(void){
    static _Alignas(16) unsigned char stack[65536];
    unsigned char *image=calloc(1,0x4539000);assert(image);g_image_delta=(intptr_t)image-UINT64_C(0x140000000);
    CPU value={.rsp=(uintptr_t)stack+sizeof(stack)-32},*cpu=&value;applied_scale=200;
    const uint64_t container=UINT64_C(0x141D78A60),text=UINT64_C(0x141DED7D8);
    uint64_t panel=make(container,"EXT_TECHNOLOGY_PANEL",0),entry=make(container,"CUSTOM",panel);wrss(entry+0xf0,.72f);wrss(entry+0xf4,.72f);
    uint64_t description=make(container,"PLATE",entry);unsigned checked=0,wrong=0,wrong_y=0,wrong_first=0;float worst=0;
    /* Layout object: none, mode 0 (the pivot follows the size), any other mode (a fixed pivot). */
    for(unsigned kind=0;kind<3;++kind)for(unsigned late=0;late<2;++late){
        uint64_t node=make(text,"NAME",description),layout=(uintptr_t)calloc(1,0x200);assert(layout);
        wr32(layout+0x134,kind==2);if(kind)wr64(node+0x1e8,layout);follows=kind==1;
        const float left=436.2f,top=300,slot=61.29f,scale=.5333f,own=slot/scale;
        widths[0]=own+12;widths[1]=own;
        for(unsigned before=0;before<=2;++before)for(unsigned after=before;after<=4;++after){
            wrss(node+0x3a0,18);wrss(node+0x37c,widths[0]);wr8(node+0x384,1);wrss(node+0x4d0,late?80:108.15f);wrss(node+0x4d4,heights[1]);
            /* The previous frame is finished, then the first recipe asked for its width. */
            wrss(node+0x100,own);wrss(node+0xd0,kind==1?-.5f*own:-20);wrss(node+0xd4,kind==1?-.5f*heights[1]:-6);wrss(node+0x210,widths[0]);wrss(node+0x214,heights[0]);wrss(node+0x104,heights[1]);
            ++phone_fix_pass;run_queue(node,0,before);
            phone_fix_center_text(cpu,node,PHONE_FIX_TECH,left,top,slot,40,scale);
            assert(fabsf(rdss(node+0x210)-own)<.01f&&fabsf(rdss(node+0x214)-heights[1])<.01f);
            /* The place of the recipe alone, with the ink it saw and the pivot the queue ends with. */
            float end=kind==1?-.5f*own:-20,end_y=kind==1?-.5f*heights[1]:-6,first=.72f*(rdss(node+0xc0)+end*rdss(node+0xf0));
            if(fabsf(first-(left+fmaxf(0,slot-(late?80:108.15f)*scale)*.5f))>.05f)++wrong_first;
            run_queue(node,before,after);if(late)wrss(node+0x4d0,108.15f); /* glyphs settled after the recipe */
            phone_fix_snapshot_text(cpu);
            phone_fix_saved *e=phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(*e));assert(e&&(e->pin_bits&8));
            run_queue(node,after,4);phone_fix_reassert(cpu);
            float drawn=.72f*(rdss(node+0xc0)+rdss(node+0xd0)*rdss(node+0xf0))+108.15f*scale*.5f,off=fabsf(drawn-(left+slot*.5f));
            ++checked;if(off>.05f){++wrong;worst=fmaxf(worst,off);}
            if(fabsf(rdss(node+0xd4)-end_y)>.01f||fabsf(.72f*(rdss(node+0xc4)+end_y*rdss(node+0xf4))-top)>.05f)++wrong_y;
        }
    }
    printf("{\"tech_name_pivot\":true,\"checked\":%u,\"wrong\":%u,\"wrong_y\":%u,\"wrong_first\":%u,\"worst\":%.2f}\n",checked,wrong,wrong_y,wrong_first,worst);return 0;
}
