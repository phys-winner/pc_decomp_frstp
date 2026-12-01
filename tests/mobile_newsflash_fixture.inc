static void check_phone_newsflash(const CPU *caller){
    static _Alignas(16) unsigned char storage[5][0x400];
    uint64_t screen=(uintptr_t)storage[0],frame=(uintptr_t)storage[1],top=(uintptr_t)storage[2];
    uint64_t toast=(uintptr_t)storage[3],ani=(uintptr_t)storage[4];
    for(unsigned i=1;i<5;++i){
        uint64_t node=(uintptr_t)storage[i];wr64(node,GVA(0x141D78A60));wr32(node+0x1e4,0x7a00+i);
        wrss(node+0xf0,1);wrss(node+0xf4,1);wr64(node+0x230,(uintptr_t)storage[i-1]);
        wr64((uintptr_t)storage[i-1]+0x220,node);
    }
    wrss(frame+0x210,1280);wrss(frame+0x214,720);
    wr64(top+0x1d8,(uintptr_t)"TOP");wrss(top+0x210,1280);wrss(top+0x214,100);wr32(top+0x13c,7);
    wr64(toast+0x1d8,(uintptr_t)"EXT_NEWSFLASH_NOTIFICATION_PANEL");
    wrss(toast+0xc0,622);wrss(toast+0xc4,169);wrss(toast+0xd0,-225);wrss(toast+0xd4,-50);
    wrss(toast+0x210,450);wrss(toast+0x214,100);wrss(toast+0x100,450);wrss(toast+0x104,100);
    wr64(ani+0x1d8,(uintptr_t)"ANI");wrss(ani+0xc0,250);wrss(ani+0xc4,59);
    wrss(ani+0x210,498);wrss(ani+0x214,110);wrss(ani+0x100,498);wrss(ani+0x104,110);
    CPU cpu=*caller;cpu.rcx=screen;scale=200;fp_mobile_ui_scale();
    float authored[4]={302,169,3,2};CPU animation=cpu;animation.rcx=toast;animation.rdx=(uintptr_t)authored;
    // Q21 also pins callbacks arriving before the first layout, accounting for authored pivots.
    fp_mobile_ui_position(&animation,position_original);
    assert(animation.rdx==(uintptr_t)authored&&rdss(toast+0xc0)==295&&rdss(toast+0xc4)==122);
    assert(rdss(toast+0xc8)==3&&rdss(toast+0xcc)==2&&authored[0]==302&&authored[1]==169);
    wrss(toast+0xc0,622);wrss(toast+0xc4,169);
    const unsigned scales[]={200,150,200,100,200,100};
    for(unsigned i=0;i<sizeof(scales)/sizeof(scales[0]);++i){
        scale=scales[i];
        for(unsigned repeat=0;repeat<12;++repeat)fp_mobile_ui_before(&cpu);
        float width=rdss(GVA(0x142980E60)),height=rdss(GVA(0x142980E64));
        float left=(width-fminf(500,width-32))*.5f;
        float x=scale>100?left+225:622,y=scale>100?height*.2f+50:169;
        assert(fabsf(rdss(toast+0xc0)-x)<.001f&&fabsf(rdss(toast+0xc4)-y)<.001f);
        assert(rdss(toast+0x210)==(scale>100?500:450)&&rdss(toast+0x214)==(scale>100?128:100));
        assert(rdss(toast+0x100)==rdss(toast+0x210)&&rdss(toast+0x104)==rdss(toast+0x214));
        assert(rdss(toast+0xd0)==-225&&rdss(toast+0xd4)==-50&&rdss(toast+0xf0)==1&&rdss(toast+0xf4)==1);
        assert(rd32(toast+0x138)==0&&rd32(toast+0x13c)==0);
        assert(fabsf(rdss(ani+0xc0)-(scale>100?0:250))<.001f&&fabsf(rdss(ani+0xc4)-(scale>100?0:59))<.001f);
        assert(rdss(ani+0x210)==(scale>100?500:498)&&rdss(ani+0x214)==(scale>100?128:110)&&rdss(ani+0xf0)==1);
        const float incoming_x[]={622,302,0};
        for(unsigned pass=0;pass<9;++pass){
            authored[0]=incoming_x[pass%3];authored[2]=(float)pass-5;authored[3]=(float)pass+2;
            float input[4];memcpy(input,authored,sizeof(input));
            animation.rdx=(uintptr_t)authored;fp_mobile_ui_position(&animation,position_original);
            assert(animation.rdx==(uintptr_t)authored&&!memcmp(input,authored,sizeof(input)));
            assert(fabsf(rdss(toast+0xc0)-x)<.001f&&fabsf(rdss(toast+0xc4)-y)<.001f);
            fp_mobile_ui_before(&cpu);
            assert(fabsf(rdss(toast+0xc0)-x)<.001f&&fabsf(rdss(toast+0xc4)-y)<.001f);
            assert(rdss(toast+0xc8)==authored[2]&&rdss(toast+0xcc)==authored[3]);
        }
    }
    // Disable Q21 on an already adapted live instance, then re-enable it and restore at 100%.
    scale=200;fp_mobile_ui_before(&cpu);fixture_ui_fix("200000");fp_mobile_ui_before(&cpu);
    assert(rdss(toast+0xc0)==182&&rdss(toast+0xc4)==169&&rdss(toast+0x210)==450&&rdss(toast+0x214)==100);
    assert(rdss(ani+0xc0)==250&&rdss(ani+0xc4)==59&&rdss(ani+0x210)==498&&rdss(ani+0x214)==110);
    fixture_ui_fix("");fp_mobile_ui_before(&cpu);
    assert(rdss(toast+0xc0)==295&&rdss(toast+0xc4)==122&&rdss(toast+0x210)==500);
    scale=100;fp_mobile_ui_before(&cpu);
    assert(rdss(toast+0xc0)==622&&rdss(toast+0xc4)==169&&rdss(toast+0x210)==450&&rdss(toast+0x214)==100);
}

static void check_mobile_newsflash(const CPU *caller){
    // Keep coverage of the legacy right-edge recipe when Q21 is explicitly disabled.
    fixture_ui_fix("200000");
    static _Alignas(16) unsigned char storage[5][0x400];
    uint64_t screen=(uintptr_t)storage[0],frame=(uintptr_t)storage[1],top=(uintptr_t)storage[2];
    uint64_t toast=(uintptr_t)storage[3],child=(uintptr_t)storage[4];
    for(unsigned i=1;i<5;++i){
        uint64_t node=(uintptr_t)storage[i];wr64(node,GVA(0x141D78A60));wr32(node+0x1e4,0x7900+i);
        wrss(node+0xf0,1);wrss(node+0xf4,1);wr64(node+0x230,(uintptr_t)storage[i-1]);
        wr64((uintptr_t)storage[i-1]+0x220,node);
    }
    wrss(frame+0x210,1280);wrss(frame+0x214,720);
    wr64(top+0x1d8,(uintptr_t)"TOP");wrss(top+0x210,1280);wrss(top+0x214,100);wr32(top+0x13c,7);
    wr64(toast+0x1d8,(uintptr_t)"EXT_NEWSFLASH_NOTIFICATION_PANEL");
    wrss(toast+0xc0,0);wrss(toast+0xc4,169);wrss(toast+0xd0,-225);wrss(toast+0xd4,-50);
    wrss(toast+0x210,450);wrss(toast+0x214,100);wrss(toast+0x100,450);wrss(toast+0x104,100);
    wrss(child+0x210,498);wrss(child+0x214,110);wrss(child+0x100,498);wrss(child+0x104,110);
    wrss(child+0xc0,250);wrss(child+0xc4,59);
    CPU cpu=*caller;cpu.rcx=screen;scale=200;fp_mobile_ui_scale();
    float authored[4]={302,169,3,2};CPU animation=cpu;animation.rcx=toast;animation.rdx=(uintptr_t)authored;
    // Native callbacks can precede layout with an already adapted X, even while the current field is zero.
    fp_mobile_ui_position(&animation,position_original);
    assert(animation.rdx==(uintptr_t)authored&&rdss(toast+0xc0)==182&&rdss(toast+0xc8)==authored[2]&&rdss(toast+0xcc)==authored[3]);
    const unsigned scales[]={200,150,200,100,200,100};
    for(unsigned i=0;i<sizeof(scales)/sizeof(scales[0]);++i){
        scale=scales[i];
        for(unsigned repeat=0;repeat<12;++repeat)fp_mobile_ui_before(&cpu);
        float width=rdss(GVA(0x142980E60));
        float expected=scale>100?fminf(622+(width-1280)*.5f,width-458):622;
        assert(fabsf(rdss(toast+0xc0)-expected)<.001f&&rdss(toast+0xc4)==169);
        assert(rdss(toast+0x210)==450&&rdss(toast+0x214)==100&&rdss(toast+0x100)==450&&rdss(toast+0x104)==100);
        assert(rdss(toast+0xd0)==-225&&rdss(toast+0xd4)==-50&&rdss(toast+0xf0)==1&&rdss(toast+0xf4)==1);
        assert(rd32(toast+0x138)==0&&rd32(toast+0x13c)==0);
        assert(rdss(child+0xc0)==250&&rdss(child+0xc4)==59&&rdss(child+0x210)==498&&rdss(child+0xf0)==1);
        const float incoming_x[]={622,302,0};
        for(unsigned native_pass=0;native_pass<9;++native_pass){
            authored[0]=incoming_x[native_pass%3];authored[2]=(float)native_pass-5;authored[3]=(float)native_pass+2;
            animation.rdx=(uintptr_t)authored;fp_mobile_ui_position(&animation,position_original);
            assert(animation.rdx==(uintptr_t)authored&&fabsf(rdss(toast+0xc0)-expected)<.001f);
            fp_mobile_ui_before(&cpu);
            assert(fabsf(rdss(toast+0xc0)-expected)<.001f&&rdss(toast+0xc4)==authored[1]);
            assert(rdss(toast+0xc8)==authored[2]&&rdss(toast+0xcc)==authored[3]);
        }
    }
    // A newly created instance may instead reach layout before its first animation callback.
    wr32(toast+0x1e4,0x7909);wrss(toast+0xc0,622);scale=200;
    for(unsigned repeat=0;repeat<12;++repeat)fp_mobile_ui_before(&cpu);
    assert(rdss(toast+0xc0)==182);
    animation.rdx=(uintptr_t)authored;fp_mobile_ui_position(&animation,position_original);
    fp_mobile_ui_before(&cpu);assert(rdss(toast+0xc0)==182);
    scale=100;fp_mobile_ui_before(&cpu);assert(rdss(toast+0xc0)==622);
    // An identical name outside TOP must retain its authored position.
    wr64(top+0x1d8,(uintptr_t)"OTHER_TOP");scale=200;fp_mobile_ui_scale();animation.rdx=(uintptr_t)authored;
    fp_mobile_ui_position(&animation,position_original);assert(rdss(toast+0xc0)==authored[0]);
    wr64(top+0x1d8,(uintptr_t)"TOP");scale=100;fp_mobile_ui_before(&cpu);
    fixture_ui_fix("");
    check_phone_newsflash(caller);
}
