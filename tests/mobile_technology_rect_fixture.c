/* Exercise production synthetic rectangle publication through the shared native dispatch stubs. */
#define main mobile_controls_full_main
#include "mobile_controls_fixture.c"
#undef main

static void check_technology_context(CPU *cpu,unsigned shown){
    test_milliseconds+=300;
    fp_mobile_camera_before(cpu);
    assert(((frostpunk_mobile_context(.4f,.5f)&4098)==4098)==shown);
    assert(((frostpunk_mobile_context(.04f,.5f)&4098)==4098)==shown);
}

int main(void){
    unsigned char *image=calloc(1,0x4539000);assert(image);
    g_image_delta=(intptr_t)image-UINT64_C(0x140000000);
    wrss(GVA(0x142980e60),1280);wrss(GVA(0x142980e64),720);
    fp_mobile_ui_scale();
    _Alignas(16) unsigned char system[0x340]={0},controller[0x240]={0},stack[2048];
    CPU cpu={.rcx=(uintptr_t)system,.rsp=(uintptr_t)stack+sizeof(stack)-32};
    wr64((uintptr_t)system+0xa0,(uintptr_t)controller);
    wrss((uintptr_t)controller+0x30,100);wrss((uintptr_t)controller+0x2c,1);
    fp_mobile_camera_before(&cpu);
    scale=200;fp_mobile_ui_scale();
    _Alignas(16) unsigned char storage[5][0x400]={0};
    uint64_t nodes[5],list[10]={0};
    const char *names[]={"","EXT_TECHNOLOGY_PANEL","ANI","TECHTREE","GOAL_ENTRIES_SCROLL_PANE"};
    const unsigned parents[]={0,0,1,2,2};
    for(unsigned i=0;i<5;++i){
        uint64_t node=nodes[i]=(uintptr_t)storage[i];list[2*i]=node;
        wr64(node,GVA(i==0?0x141D7B0B0:i>=3?0x141DA74C8:0x141D78A60));
        wr64(node+0x1d8,(uintptr_t)names[i]);wr32(node+0x1e4,60000+i);
        wrss(node+0xf0,1);wrss(node+0xf4,1);wrss(node+0x12c,1);
        if(i)wr64(node+0x230,nodes[parents[i]]);
        if(i>=3){
            wrss(node+0xc0,i==3?78:12);wrss(node+0xc4,98);
            wrss(node+0x100,i==3?536:60);wrss(node+0x104,202);wr32(node+0x370,1);
        }
    }
    wr64(GVA(0x142A89088),(uintptr_t)list);wr32(GVA(0x142A89090),5);
    wr32(nodes[1]+0x270,1);
    check_technology_context(&cpu,1);check_technology_context(&cpu,1);
    wr32(nodes[1]+0x1e0,2);check_technology_context(&cpu,0);
    wr32(nodes[1]+0x1e0,0);check_technology_context(&cpu,1);
    wr32(nodes[1]+0x270,0);check_technology_context(&cpu,0);
    wr32(nodes[1]+0x270,1);check_technology_context(&cpu,1);
    wrss(nodes[2]+0x12c,0);check_technology_context(&cpu,0);
    wrss(nodes[2]+0x12c,1);check_technology_context(&cpu,1);
    wr32(nodes[1]+0x30,2);check_technology_context(&cpu,0);
    wr32(nodes[1]+0x30,0);wr32(nodes[1]+0x34,2);check_technology_context(&cpu,0);
    wr32(nodes[1]+0x34,0);check_technology_context(&cpu,1);
    assert(rd32(nodes[3]+0x370)==1&&rd32(nodes[4]+0x370)==1);
    free(image);
    puts("{\"success\":true,\"technology_rect_visibility\":true}");
    return 0;
}
