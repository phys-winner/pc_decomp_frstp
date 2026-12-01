/* Reuse the production camera fixture's dispatch stubs without its unrelated UI assertions. */
#define main mobile_controls_full_main
#include "mobile_controls_fixture.c"
#undef main

int main(void){
    unsigned char *image=calloc(1,0x4539000);assert(image);
    g_image_delta=(intptr_t)image-UINT64_C(0x140000000);
    _Alignas(16) unsigned char system[0x340]={0},controller[0x240]={0},stack[2048];
    _Alignas(16) unsigned char placement[0x21e0]={0},manager[0x100]={0},painter[0x100]={0};
    CPU cpu={.rcx=(uintptr_t)system,.rsp=(uintptr_t)stack+sizeof(stack)-32};
    wr64((uintptr_t)system+0xa0,(uintptr_t)controller);
    wrss((uintptr_t)controller+0x30,100);wrss((uintptr_t)controller+0x2c,1);
    wr64(GVA(0x143ff63e8),(uintptr_t)placement);wr64((uintptr_t)placement,GVA(0x142014120));
    wr32((uintptr_t)placement+0x2068,1);
    wr64((uintptr_t)manager+0x80,(uintptr_t)painter);wr64((uintptr_t)painter,GVA(0x1421381E0));
    wr64((uintptr_t)painter+0x20,1);
    cpu.rcx=(uintptr_t)manager;fp_mobile_painters_created(&cpu,created_original);cpu.rcx=(uintptr_t)system;
    fp_mobile_camera_before(&cpu);
    assert(!frostpunk_mobile_submit(11,1,0,0,0));
    assert(!frostpunk_mobile_submit(11,0,1,0,0));
    assert(!frostpunk_mobile_submit(11,0,0,1,0));
    assert(!frostpunk_mobile_submit(11,0,0,0,.1f));
    assert(!frostpunk_mobile_submit(12,0,0,0,0));
    /* A negative fractional gesture remainder must not swallow a discrete clockwise turn. */
    assert(frostpunk_mobile_submit(3,0,0,0,-.2f));fp_mobile_camera_before(&cpu);
    assert(building_calls==0);
    for(unsigned i=0;i<3;++i)assert(frostpunk_mobile_submit(11,0,0,0,0));
    for(unsigned i=1;i<=3;++i){fp_mobile_camera_before(&cpu);assert(building_calls==i);}
    fp_mobile_camera_before(&cpu);assert(building_calls==3);
    /* Stale preview, wrong painter, absent placement, wrong placement, empty placement, no painter. */
    for(unsigned invalid=0;invalid<6;++invalid){
        wr64((uintptr_t)painter,GVA(0x1421381E0));wr64((uintptr_t)painter+0x20,1);
        wr64(GVA(0x143ff63e8),(uintptr_t)placement);wr64((uintptr_t)placement,GVA(0x142014120));
        wr32((uintptr_t)placement+0x2068,1);wr64((uintptr_t)manager+0x80,(uintptr_t)painter);
        assert(frostpunk_mobile_submit(11,0,0,0,0));
        if(invalid==0)wr64((uintptr_t)painter+0x20,0);
        if(invalid==1)wr64((uintptr_t)painter,GVA(0x142138308));
        if(invalid==2)wr64(GVA(0x143ff63e8),0);
        if(invalid==3)wr64((uintptr_t)placement,0);
        if(invalid==4)wr32((uintptr_t)placement+0x2068,0);
        if(invalid==5)wr64((uintptr_t)manager+0x80,0);
        fp_mobile_camera_before(&cpu);assert(building_calls==3);
    }
    /* Dropped requests must not replay when a fresh preview appears. */
    wr64((uintptr_t)manager+0x80,(uintptr_t)painter);
    fp_mobile_camera_before(&cpu);assert(building_calls==3);
    assert(frostpunk_mobile_submit(11,0,0,0,0));fp_mobile_camera_destroy();
    fp_mobile_camera_before(&cpu);assert(building_calls==3);
    free(image);
    puts("{\"success\":true,\"rotate_button_one_per_frame\":true,\"stale_requests_dropped\":true,\"gesture_remainder_independent\":true}");
    return 0;
}
