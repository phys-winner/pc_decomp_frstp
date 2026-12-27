/* Real window facade contract, with deterministic guest cursor/HIT data. */
static unsigned q26_window,q26_held,q26_fail_warp,q26_moves;
static int32_t q26_cursor[2],q26_trace[16][2];
int win64_window_call(CPU *cpu,const char *name){
    if(!q26_window){cpu->rax=!strcmp(name,"GetAsyncKeyState")?0x8000:0;return 1;}
    if(!strcmp(name,"GetAsyncKeyState")){assert(cpu->rcx==1);cpu->rax=q26_held?0x8000:0;}
    else if(!strcmp(name,"GetCursorPos")){memcpy((void*)(uintptr_t)cpu->rcx,q26_cursor,8);cpu->rax=1;}
    else if(!strcmp(name,"GetForegroundWindow"))cpu->rax=1;
    else if(!strcmp(name,"GetClientRect")){
        assert(cpu->rcx==1);int32_t rect[4]={0,0,2424,1080};memcpy((void*)(uintptr_t)cpu->rdx,rect,16);cpu->rax=1;
    } else if(!strcmp(name,"SetCursorPos")){
        assert(cpu->rcx<2424&&cpu->rdx<1080);
        if(q26_fail_warp){cpu->rax=0;return 1;}
        q26_cursor[0]=(int32_t)cpu->rcx;q26_cursor[1]=(int32_t)cpu->rdx;
        assert(q26_moves<16);memcpy(q26_trace[q26_moves++],q26_cursor,8);cpu->rax=1;
    } else assert(!"unexpected Q26 window action (no click or destructive action is permitted)");
    return 1;
}

static void check_q26(CPU *caller){
    static _Alignas(16) unsigned char nodes[5][0x500],hit[0x50];
    uint64_t screen=(uintptr_t)nodes[0],frame=(uintptr_t)nodes[1],hud=(uintptr_t)nodes[2],card=(uintptr_t)nodes[3],button=(uintptr_t)nodes[4];
    const char *names[]={"","FRAME","HUD","EXT_SELECTION_PANEL","DECONSTRUCT_BUTTON"};
    for(unsigned i=0;i<5;++i){uint64_t n=(uintptr_t)nodes[i];
        wr64(n,GVA(i?0x141D78A60:0x141D7B0B0));wr64(n+0x1d8,(uintptr_t)names[i]);
        wrss(n+0xf0,1);wrss(n+0xf4,1);wr32(n+0x1e4,60000+i);
        if(i){wr64(n+0x230,(uintptr_t)nodes[i-1]);wr64((uintptr_t)nodes[i-1]+0x220,n);}
    }
    wr32(button+0x1e0,0x10);wr64(button+0x248,screen);
    wr64(screen+0x2f0,(uintptr_t)hit);wr32(screen+0x2f8,1);
    wr32((uintptr_t)hit+0x40,60004);wr32((uintptr_t)hit+0x44,0x10);
    for(unsigned v=0;v<4;++v){
        wrss((uintptr_t)hit+v*16,2*(v&1?.60508f:.55603f)-1);
        wrss((uintptr_t)hit+v*16+4,1-2*(v&2?.60627f:.46618f));
    }
    CPU cpu=*caller;cpu.rcx=screen;unsigned saved_scale=scale;scale=100;
    fixture_ui_fix("");fixture_q26_probe("");q26_window=1;q26_moves=0;
    assert(frostpunk_mobile_submit(8,1,0,0,0));
    wr32(card+0x1e0,2);fp_mobile_ui_before(&cpu);
    q26_cursor[0]=1407;q26_cursor[1]=579;q26_held=1;wr32(card+0x1e0,1);
    fp_mobile_ui_before(&cpu);assert(q26_moves==0); // never warp a pressed pointer
    q26_held=0;fp_mobile_ui_before(&cpu);assert(q26_moves==1&&q26_cursor[0]==151&&q26_cursor[1]==540);
    fp_mobile_ui_before(&cpu);assert(q26_moves==1); // one suppression per visible opening
    wr32(card+0x1e0,2);fp_mobile_ui_before(&cpu);fixture_q26_probe("101");
    q26_cursor[0]=100;q26_cursor[1]=100;wr32(card+0x1e0,1);fp_mobile_ui_before(&cpu);
    assert(q26_moves==3&&q26_trace[1][0]==1407&&q26_trace[1][1]==579);
    assert(q26_trace[2][0]==151&&q26_trace[2][1]==540); // actual HIT-centre injection followed by real suppression
    wr32(card+0x1e0,2);fp_mobile_ui_before(&cpu);wr32(card+0x1e0,1);fp_mobile_ui_before(&cpu);
    assert(q26_moves==4); // same token does not inject again after reopening
    wr32(card+0x1e0,2);fp_mobile_ui_before(&cpu);fixture_ui_fix("10");fixture_q26_probe("102");
    wr32(card+0x1e0,1);fp_mobile_ui_before(&cpu);
    assert(q26_moves==5&&q26_cursor[0]==1407&&q26_cursor[1]==579); // negative A/B leaves native hover in place
    fp_mobile_ui_before(&cpu);assert(q26_moves==5);
    wr32(card+0x1e0,2);fp_mobile_ui_before(&cpu);fixture_ui_fix("");fixture_q26_probe("");
    q26_fail_warp=1;wr32(card+0x1e0,1);fp_mobile_ui_before(&cpu);assert(q26_moves==5);
    q26_fail_warp=0;fp_mobile_ui_before(&cpu);assert(q26_moves==6&&q26_cursor[0]==151&&q26_cursor[1]==540);
    wr32(card+0x1e0,2);fp_mobile_ui_before(&cpu);
    q26_window=0;assert(frostpunk_mobile_submit(8,0,0,0,0));scale=saved_scale;fp_mobile_ui_scale();
    puts("{\"success\":true,\"q26_natural_and_injected_hover_suppression\":true}");
    (void)frame;(void)hud;
}
