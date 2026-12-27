/* Realistic centred pivots and callback feedback from the V2 warning dump. */
static uint64_t g2_native_replay[3];
static uint64_t g2_native_font_node;static float g2_native_font_expected;
static void (*const g2_before_native)(CPU*)=fp_mobile_ui_before;
static void g2_frame(CPU *cpu){
    uint64_t screen=cpu->rcx;g2_forbid_size_consumer=1;
    fp_mobile_ui_before(cpu);
    /* Native text submission observes the layout here, before the after hook.
     * The round-5 fixture checked only the enlarged final state and missed it. */
    if(g2_native_font_node)assert(rdss(g2_native_font_node+0x3a0)==g2_native_font_expected);
    /* Native animation/text layout writes these fields directly, bypassing
     * F99F00. V5 shows precisely these settled title/type/body positions. */
    if(g2_native_replay[0]){
        const float positions[][2]={{624,212},{468,172},{147,24}};
        for(unsigned i=0;i<3;++i){wrss(g2_native_replay[i]+0xc0,positions[i][0]);wrss(g2_native_replay[i]+0xc4,positions[i][1]);}
    }
    fp_mobile_ui_after(cpu,screen);g2_forbid_size_consumer=0;
    unsigned count=g2_queue_count;g2_queue_count=0;
    for(unsigned i=0;i<count;++i){
        g2_queued_command q=g2_queue[i];CPU c=*cpu;c.rcx=q.node;c.rdx=(uintptr_t)q.value;
        if(q.target==UINT64_C(0x140ec46e0))memcpy((void*)(uintptr_t)(q.node+0xf0),q.value,16);
        else dispatch(&c,q.target);
    }
}
#define fp_mobile_ui_before g2_frame
static void g2_node(uint64_t node,const char *name,uint32_t id,uint64_t type,float w,float h){
    wr64(node,GVA(type));wr64(node+0x1d8,(uintptr_t)name);wr32(node+0x1e4,id);
    wrss(node+0xf0,1);wrss(node+0xf4,1);wrss(node+0x100,w);wrss(node+0x104,h);
    wrss(node+0x210,w);wrss(node+0x214,h);
    if(type==UINT64_C(0x141DED7D8)){
        wrss(node+0x3a0,14);wrss(node+0x37c,w);wrss(node+0x4d0,80);wrss(node+0x4d4,24);
    }
}
static void g2_child(uint64_t parent,uint64_t child){
    wr64(child+0x230,parent);wr64(child+0x240,rd64(parent+0x220));wr64(parent+0x220,child);
}
static float g2_left(uint64_t n){return rdss(n+0xc0)+rdss(n+0xd0)*rdss(n+0xf0);}
static float g2_top(uint64_t n){return rdss(n+0xc4)+rdss(n+0xd4)*rdss(n+0xf4);}
static float g2_ink_center(uint64_t n){return g2_left(n)+rdss(n+0x4d0)*rdss(n+0xf0)*.5f;}
/* The engine deletes the widgets, then their memory is used again. */
static void g2_delete(unsigned char (*nodes)[0x600],unsigned count){for(unsigned i=0;i<count;++i)guest_destroy((uintptr_t)nodes[i],0x600);memset(nodes,0,count*0x600);}
static void check_g2_cache_reloads(const CPU *caller){
    enum {CAPTIONS=480,GENERATIONS=12};
    unsigned char (*batch)[0x600]=calloc(CAPTIONS+3,0x600);assert(batch);
    _Alignas(16) unsigned char retained[4][0x600]={0};
    uint64_t held=(uintptr_t)retained[0],held_root=(uintptr_t)retained[1],held_parent=(uintptr_t)retained[2],held_text=(uintptr_t)retained[3];
    uint64_t screen=(uintptr_t)batch[0],root=(uintptr_t)batch[1],parent=(uintptr_t)batch[2];
    uint64_t handles[2]={(uintptr_t)&held,(uintptr_t)&screen};
    uint64_t old_data=rd64(GVA(0x1429822D0));unsigned old_count=rd32(GVA(0x1429822D0)+8);
    g2_node(held,"",59000,UINT64_C(0x141D7B0B0),640,360);
    g2_node(held_root,"EXT_NOTIFICATION_PANEL",59001,UINT64_C(0x141D78A60),200,50);
    g2_node(held_parent,"TUTORIAL_NOTIFICATION",59002,UINT64_C(0x141D78A60),200,50);
    g2_node(held_text,"TEXT",59003,UINT64_C(0x141DED7D8),200,50);wrss(held_text+0x3a0,11);
    g2_child(held,held_root);g2_child(held_root,held_parent);g2_child(held_parent,held_text);
    CPU cpu=*caller;cpu.rcx=held;scale=200;fixture_ui_fix("");
    g2_native_font_node=held_text;g2_native_font_expected=24;g2_frame(&cpu);g2_native_font_node=0;assert(rdss(held_text+0x3a0)==24);
    wr32(held_root+0x1e0,2); /* Hidden live owner must retain its original font11. */
    wr64(GVA(0x1429822D0),(uintptr_t)handles);wr32(GVA(0x1429822D0)+8,2);
    for(unsigned generation=0;generation<GENERATIONS;++generation){
        g2_delete(batch,CAPTIONS+3);
        unsigned id=60000+generation*512;
        g2_node(screen,"",id,UINT64_C(0x141D7B0B0),640,360);
        g2_node(root,"EXT_NOTIFICATION_PANEL",id+1,UINT64_C(0x141D78A60),200,50);
        g2_node(parent,"TUTORIAL_NOTIFICATION",id+2,UINT64_C(0x141D78A60),200,50);
        g2_child(screen,root);g2_child(root,parent);
        for(unsigned i=0;i<CAPTIONS;++i){uint64_t n=(uintptr_t)batch[i+3];g2_node(n,"TEXT",id+i+3,UINT64_C(0x141DED7D8),200,50);g2_child(parent,n);}
        cpu.rcx=screen;g2_native_font_node=(uintptr_t)batch[3];g2_native_font_expected=24;g2_frame(&cpu);g2_native_font_node=0;
        for(unsigned i=0;i<CAPTIONS;++i)assert(rdss((uintptr_t)batch[i+3]+0x3a0)==24);
    }
    /* A later real item must still fit after 5,760 replaced text identities. */
    g2_delete(batch,CAPTIONS+3);
    g2_node(screen,"",69000,UINT64_C(0x141D7B0B0),640,360);
    g2_node(root,"EXT_ECONOMY_PANEL",69001,UINT64_C(0x141D78A60),640,360);
    g2_node(parent,"WORKFORCE_HEADER_BUTTON",69002,UINT64_C(0x141D79F78),80,38);
    uint64_t workforce=(uintptr_t)batch[3];g2_node(workforce,"workforce_column_text",53016,UINT64_C(0x141DED7D8),80,38);wrss(workforce+0x3a0,21);
    g2_child(screen,root);g2_child(root,parent);g2_child(parent,workforce);cpu.rcx=screen;
    g2_native_font_node=workforce;g2_native_font_expected=17;g2_frame(&cpu);g2_native_font_node=0;
    assert(rdss(workforce+0x3a0)==17&&rdss(workforce+0xc0)==8&&rdss(workforce+0x37c)==64);
    fixture_ui_fix("2020");g2_frame(&cpu);assert(rdss(workforce+0x3a0)==21&&rdss(workforce+0xc0)==0&&rdss(workforce+0x37c)==80);
    /* The collector must not discard a hidden, separately owned baseline. */
    wr32(held_root+0x1e0,0);cpu.rcx=held;fixture_ui_fix("1000");g2_frame(&cpu);assert(rdss(held_text+0x3a0)==11);
    fixture_ui_fix("");scale=100;g2_frame(&cpu);
    wr64(GVA(0x1429822D0),old_data);wr32(GVA(0x1429822D0)+8,old_count);free(batch);
    puts("{\"g2_cache_reload_identities\":5760,\"hidden_owner_baseline_retained\":true,\"workforce_after_reloads\":true}");
}
static void check_g2_labels_after_reloads(const CPU *caller){
    _Alignas(16) unsigned char storage[23][0x600]={0};uint64_t n[23];
    const char *names[]={"","EXT_TUTORIAL_SUMMARY_PANEL","SUMMARY_ROW","TEXT","Close TXT","COLUMN_HEADER","TEXT","DESCRIPTION_TITLE","disable_tutorial_text",
        "EXT_RESOURCES_PANEL","TEXT_TIME","TEXT_WORKTIME","TEXT_DATE","DAY_NUMBER_TEXT","DAY_CELL","DAY_TEXT","DESCRIPTION_SCROLL_PANE","DESCRIPTION_TEXT"};
    const unsigned parents[]={0,0,1,2,1,1,5,1,1,0,9,9,9,9,9,14,1,16};
    for(unsigned i=0;i<18;++i){
        unsigned text=i==3||i==4||i==6||i==7||i==8||(i>=10&&i<=13)||i==15||i==17;
        n[i]=(uintptr_t)storage[i];g2_node(n[i],names[i],58000+i,i==0?UINT64_C(0x141D7B0B0):text?UINT64_C(0x141DED7D8):i==16?UINT64_C(0x141DA74C8):UINT64_C(0x141D78A60),200,50);
        if(i)g2_child(n[parents[i]],n[i]);
        if(text&&i>=10&&i<=15)wrss(n[i]+0x3a0,12);
    }
    for(unsigned i=18;i<23;++i){
        n[i]=(uintptr_t)storage[i];g2_node(n[i],i==18?"bottom_decoration":i<21?"flower_gfx":"line_deco",58000+i,
            i==18?UINT64_C(0x141D78A60):UINT64_C(0x141DA2AA8),i==18?600:i<21?91:210,i==18?52:i<21?85:71);
        g2_child(i==18?n[1]:n[18],n[i]);
    }
    wrss(n[18]+0xc0,308.5f);wrss(n[18]+0xc4,677);wrss(n[18]+0xf0,.75f);wrss(n[18]+0xf4,.75f);
    wrss(n[19]+0xc0,50);wrss(n[19]+0xc4,-20);wrss(n[20]+0xc0,559);wrss(n[20]+0xc4,-19);wrss(n[20]+0xf4,-1);
    wrss(n[21]+0xc0,375);wrss(n[21]+0xc4,-8);wrss(n[22]+0xc0,231);wrss(n[22]+0xc4,-8);wrss(n[22]+0xf0,-1);
    CPU cpu=*caller;cpu.rcx=n[0];scale=200;g2_frame(&cpu);
    const unsigned indices[]={3,4,6,7,8,10,11,12,13,15,17};
    const float fonts[]={24,25,28,34,22,14,14,14,16,14,36};
    for(unsigned i=0;i<sizeof(indices)/sizeof(*indices);++i)assert(rdss(n[indices[i]]+0x3a0)==fonts[i]);
    assert(fabsf(g2_ink_center(n[8])-536)<.01f);
    assert(rdss(n[18]+0xc4)-104*rdss(n[18]+0xf4)>642);
    assert(rdss(n[18]+0xc4)+65*rdss(n[18]+0xf4)<g2_top(n[8]));
    fixture_ui_fix("400");g2_frame(&cpu);assert(rdss(n[18]+0xc0)==308.5f&&rdss(n[18]+0xc4)==677&&rdss(n[18]+0xf0)==.75f);
    fixture_ui_fix("");g2_frame(&cpu);
    scale=100;g2_frame(&cpu);
    assert(rdss(n[18]+0xc0)==308.5f&&rdss(n[18]+0xc4)==677&&rdss(n[18]+0xf0)==.75f);
    puts("{\"g2_post_reload_q11_fonts\":true,\"g2_post_reload_q22_body\":true,\"g2_post_reload_q28_fonts\":true}");
}
#include "mobile_f1_fixture.inc"
/* A native flow can expose the authored x to the late snapshot and consume a
 * queued phone position afterward. That must not become next frame's slot. */
static void check_construction_caption_replay(const CPU *caller){
    _Alignas(16) unsigned char storage[4][0x600]={0};
    uint64_t screen=(uintptr_t)storage[0],root=(uintptr_t)storage[1];
    uint64_t button=(uintptr_t)storage[2],text=(uintptr_t)storage[3];
    g2_node(screen,"",71000,UINT64_C(0x141D7B0B0),640,360);
    g2_node(root,"EXT_CONSTRUCTION_PANEL",71001,UINT64_C(0x141D78A60),640,360);
    g2_node(button,"BUILDING_BUTTON",71002,UINT64_C(0x141D79F78),110,110);
    g2_node(text,"TEXT",71003,UINT64_C(0x141DED7D8),87,24);
    wrss(text+0xc0,11);wrss(text+0xc4,100);wrss(text+0x3a0,20);
    g2_child(screen,root);g2_child(root,button);g2_child(button,text);
    CPU cpu=*caller;cpu.rcx=screen;scale=200;fixture_ui_fix("");
    float expected=0;
    for(unsigned i=0;i<120;++i){
        g2_before_native(&cpu);
        float final=rdss(text+0xc0);
        if(!i){expected=final;assert(expected>11.1f);}
        assert(fabsf(final-expected)<.01f);
        wrss(text+0xc0,11); /* native flow before late snapshot */
        fp_mobile_ui_after(&cpu,screen);
        wrss(text+0xc0,final); /* queued pinned position after late snapshot */
        if(i==40){
            wr8(text+0x40e,1); /* native text refresh is temporarily not ready */
            g2_before_native(&cpu);fp_mobile_ui_after(&cpu,screen);
            wr8(text+0x40e,0);
        }
    }
    fixture_ui_fix("800000000");g2_frame(&cpu);
    assert(fabsf(rdss(text+0xc0)-11)<.01f);
    puts("{\"construction_caption_replay_120_frames\":true,\"disable_restores_authored_slot\":true}");
}
static void check_hud_newsflash_flags(const CPU *caller){
    enum {SCREEN, QUEST, OBJECTIVES, OBJECTIVE_PANEL, OBJECTIVE_ICON, OBJECTIVE, BANNER, TUTORIAL, RIBBON,
          TUTORIAL_ICON, CAPTION, FLASH, MILESTONE, WARNING, SEQUENCE, COUNT};
    _Alignas(16) unsigned char storage[COUNT][0x600]={0};uint64_t nodes[COUNT];
    const char *names[]={"","EXT_QUEST_PANEL","OBJECTIVES","OBJECTIVE_PANEL","icon","TEXT","EXT_NOTIFICATION_PANEL",
        "TUTORIAL_NOTIFICATION_PANEL","TUTORIAL_NOTIFICATION","icon","TEXT","EXT_NEWSFLASH_NOTIFICATION_PANEL",
        "EXT_NEWSFLASH_MILESTONE_NOTIFICATION_PANEL","EXT_DILEMMA_SMALL_PANEL","EXT_SEQUENCE_MESSAGE_PANEL"};
    const unsigned parents[]={0,SCREEN,QUEST,OBJECTIVES,OBJECTIVE_PANEL,OBJECTIVE_PANEL,SCREEN,BANNER,TUTORIAL,
        RIBBON,RIBBON,SCREEN,SCREEN,SCREEN,SCREEN};
    for(unsigned i=0;i<COUNT;++i){
        nodes[i]=(uintptr_t)storage[i];
        g2_node(nodes[i],names[i],72000+i,i==SCREEN?UINT64_C(0x141D7B0B0):i==OBJECTIVE||i==CAPTION
            ?UINT64_C(0x141DED7D8):UINT64_C(0x141D78A60),i==SCREEN?640:180,i==SCREEN?360:40);
        if(i)g2_child(nodes[parents[i]],nodes[i]);
    }
    uint64_t quest=nodes[QUEST],tutorial=nodes[TUTORIAL],screen=nodes[SCREEN];
    CPU cpu=*caller;cpu.rcx=screen;fixture_ui_fix("");
    hud_flag_targets[0]=quest;hud_flag_targets[1]=tutorial;
    for(unsigned native_ui=0;native_ui<=1;++native_ui){
        scale=native_ui?100:200;
        for(unsigned deferred=0;deferred<=1;++deferred){
            hud_flag_deferred=deferred;hud_flag_requests=0;
            wr32(quest+0x1e0,0x200);wr32(tutorial+0x1e0,0x400);
            for(unsigned frame=0;frame<6;++frame){
                unsigned flash=frame>=1&&frame<=3,milestone=frame==4;
                wr32(nodes[FLASH]+0x1e0,flash?0:2);wr32(nodes[MILESTONE]+0x1e0,milestone?0:2);
                wr32(nodes[WARNING]+0x1e0,2);wr32(nodes[SEQUENCE]+0x1e0,2);
                /* Existing native hide, consumed between passes. On the next frame
                 * the port must not clear it, and native show returns both HUDs. */
                if(frame==2||frame==3){hud_flag_enqueue(quest,frame==2);hud_flag_enqueue(tutorial,frame==2);}
                g2_before_native(&cpu);
                assert(rd32(quest+0x1e0)==(frame==3?0x202u:0x200u));
                assert(rd32(tutorial+0x1e0)==(frame==3?0x402u:0x400u));
                /* A native-hidden tutorial is not reformatted in the before pass. */
                assert(rdss(nodes[CAPTION]+0x3a0)==(native_ui||frame==3?14:24));
                hud_flag_flush();
                fp_mobile_ui_after(&cpu,screen);hud_flag_flush();
                assert(rd32(quest+0x1e0)==(frame==2?0x202u:0x200u));
                assert(rd32(tutorial+0x1e0)==(frame==2?0x402u:0x400u));
                assert(!hud_flag_requests);
            }
        }
    }
    hud_flag_deferred=0;scale=200;
    wr32(nodes[SEQUENCE]+0x1e0,0);fp_mobile_ui_before(&cpu);
    assert(rd32(tutorial+0x1e0)==0x402&&rd32(quest+0x1e0)==0x200);
    fixture_ui_fix("1000");fp_mobile_ui_before(&cpu);assert(rd32(tutorial+0x1e0)==0x400);
    wr32(nodes[SEQUENCE]+0x1e0,2);wr32(nodes[WARNING]+0x1e0,0);
    fp_mobile_ui_before(&cpu);assert(rd32(tutorial+0x1e0)==0x402);
    fixture_ui_fix("10000");fp_mobile_ui_before(&cpu);assert(rd32(tutorial+0x1e0)==0x400);
    hud_flag_targets[0]=hud_flag_targets[1]=0;
    fixture_ui_fix("");scale=100;fp_mobile_ui_before(&cpu);g2_delete(storage,COUNT);
    puts("{\"newsflash_hud_phase_ownership\":true}");
}
static void check_g2_readability(const CPU *caller,unsigned baseline){
    check_hud_newsflash_flags(caller);
    check_f1_layout(caller);
    check_g2_cache_reloads(caller);
    check_g2_labels_after_reloads(caller);
    _Alignas(16) unsigned char storage[40][0x600]={0};uint64_t n[40];
    for(unsigned i=0;i<40;++i){n[i]=(uintptr_t)storage[i];g2_node(n[i],"",53000+i,UINT64_C(0x141D78A60),64,64);}
    g2_deferred_fixture=1;
    uint64_t screen=n[0],root=n[1],mask=n[2],main=n[3],title=n[4],flow=n[5],body=n[6],choices=n[7],art=n[8],picture=n[9];
    g2_node(screen,"",53000,UINT64_C(0x141D7B0B0),640,360);
    g2_node(root,"EXT_DILEMMA_SMALL_PANEL",53001,UINT64_C(0x141D78A60),1280,720);
    g2_node(mask,"SFX_MASK",53002,UINT64_C(0x141D796F8),0,0);
    g2_node(main,"MAIN",53003,UINT64_C(0x141D796F8),0,0);
    g2_node(title,"TITLE_TEXT",53004,UINT64_C(0x141DED7D8),658,84);
    g2_node(flow,"DESCRIPTION_LAYOUT",53005,UINT64_C(0x141DE0A48),6,163);
    g2_node(body,"DESCRIPTION_TEXT",53006,UINT64_C(0x141DED7D8),294,48);
    g2_node(choices,"CHOICES",53007,UINT64_C(0x141DE0A48),270,36);
    g2_node(art,"foreground_image_anim",53008,UINT64_C(0x141DA2AA8),800,800);
    g2_node(picture,"FOREGROUND_IMAGE",53009,UINT64_C(0x141DA2AA8),350,350);
    wrss(title+0xc0,579);wrss(title+0xc4,229);wrss(title+0xd0,-329);wrss(title+0xd4,-42);wrss(title+0x3a0,28);
    wrss(flow+0xc0,435);wrss(flow+0xc4,343.5f);wrss(flow+0xd0,-3);wrss(flow+0xd4,-81.5f);
    wrss(body+0xc0,147);wrss(body+0xc4,24);wrss(body+0xd0,-147);wrss(body+0xd4,-24);wrss(body+0x3a0,16);
    wrss(choices+0xc0,443);wrss(choices+0xc4,396);wrss(art+0xc0,223);wrss(art+0xc4,-34);
    wrss(picture+0xc0,122);wrss(picture+0xc4,191);
    g2_child(screen,root);g2_child(root,art);g2_child(art,picture);g2_child(root,mask);g2_child(mask,main);
    g2_child(main,title);g2_child(main,flow);g2_child(flow,body);g2_child(main,choices);
    uint64_t subtitle=n[39];g2_node(subtitle,"ARC_SUBTITLE_TEXT",53039,UINT64_C(0x141DED7D8),346,84);
    wrss(subtitle+0xc0,579);wrss(subtitle+0xc4,207);wrss(subtitle+0xd0,-173);wrss(subtitle+0xd4,-42);wrss(subtitle+0xf0,.8f);wrss(subtitle+0xf4,.8f);g2_child(main,subtitle);
    uint64_t ornament=n[32],ornament_child=n[33],title_dot=n[34],title_line=n[35];
    g2_node(ornament,"arc_title_ornament_move_contrainer",53032,UINT64_C(0x141D78A60),64,64);g2_child(main,ornament);
    g2_node(ornament_child,"doted_line_Title",53033,UINT64_C(0x141DA2AA8),320.202f,110.526f);
    wrss(ornament_child+0xc0,261);wrss(ornament_child+0xc4,154);wrss(ornament_child+0xf0,.99f);wrss(ornament_child+0xf4,.95f);g2_child(ornament,ornament_child);
    g2_node(title_dot,"doted_line_Title",53034,UINT64_C(0x141DA2AA8),320.202f,110.526f);
    wrss(title_dot+0xc0,895);wrss(title_dot+0xc4,205);wrss(title_dot+0xf0,-.99f);wrss(title_dot+0xf4,.95f);g2_child(main,title_dot);
    g2_node(title_line,"Line",53035,UINT64_C(0x141DA2AA8),168,94);wrss(title_line+0xc0,410);wrss(title_line+0xc4,177);g2_child(main,title_line);
    uint64_t banner=n[36],tutorial=n[37];g2_node(banner,"EXT_NOTIFICATION_PANEL",53036,UINT64_C(0x141D78A60),452,65);g2_child(screen,banner);
    g2_node(tutorial,"TUTORIAL_NOTIFICATION_PANEL",53037,UINT64_C(0x141D78A60),452,65);g2_child(banner,tutorial);
    /* ui_find_named formerly exhausted its 24k budget on inactive templates
     * before reaching the late warning. The visible-only scan must skip them. */
    unsigned char *inactive=calloc(1,0x280*(1+256+256*128));assert(inactive);
    uint64_t inactive_root=(uintptr_t)inactive;g2_node(inactive_root,"",55000,UINT64_C(0x141D78A60),64,64);wr32(inactive_root+0x1e0,2);g2_child(screen,inactive_root);
    for(unsigned i=0;i<256;++i){
        uint64_t parent=inactive_root+0x280*(1+i);g2_child(inactive_root,parent);
        for(unsigned j=0;j<128;++j)g2_child(parent,inactive_root+0x280*(1+256+i*128+j));
    }
    CPU cpu=*caller;cpu.rcx=screen;scale=200;fixture_ui_fix("");
    g2_native_replay[0]=title;g2_native_replay[1]=subtitle;g2_native_replay[2]=body;
    for(unsigned frame=0;frame<3;++frame){
        fp_mobile_ui_before(&cpu);
        assert(fabsf(rdss(mask+0xc0)+55.2f)<.01f&&fabsf(rdss(mask+0xc4)+18.8f)<.01f);
        assert(fabsf(rdss(mask+0xf0)-.56f)<.001f);
        assert(rdss(banner+0xf0)==1&&rdss(banner+0xf4)==1&&(rd32(tutorial+0x1e0)&2));
        assert(fabsf(g2_ink_center(title)-495)<.01f&&g2_top(title)==170);
        assert(rdss(title+0x37c)==400&&rdss(subtitle+0x37c)==400&&rdss(body+0x37c)==390);
        assert(rdss(title+0x3a0)==34&&rdss(subtitle+0x3a0)==22);
        assert(fabsf(g2_ink_center(subtitle)-495)<.01f&&g2_top(subtitle)==130&&g2_top(subtitle)+rdss(subtitle+0x104)<g2_top(title));
        assert(g2_left(flow)==300&&g2_top(flow)==270&&g2_left(body)==0&&g2_top(body)==0);
        assert(g2_top(title)+rdss(title+0x104)<g2_top(flow));
        float ornament_top=g2_top(ornament)+g2_top(ornament_child)*rdss(ornament+0xf4);
        float ornament_bottom=ornament_top+rdss(ornament_child+0x104)*rdss(ornament_child+0xf4)*rdss(ornament+0xf4);
        assert(ornament_top>g2_top(title)+rdss(title+0x104)&&ornament_bottom<g2_top(flow));
        assert(g2_top(title_dot)>g2_top(title)+rdss(title+0x104)&&g2_top(title_dot)+rdss(title_dot+0x104)*rdss(title_dot+0xf4)<g2_top(flow));
        assert(g2_top(title_line)>242&&g2_top(title_line)+rdss(title_line+0x104)*rdss(title_line+0xf4)<270);
        assert(g2_top(flow)+rdss(body+0x104)<g2_top(choices));
        /* The visible character is the 350x350 picture inside the 800x800 art node. Since the owner's list of 12-01
         * (0.5-dev, dilemma_art) it is drawn at .8, higher, and stands on the 640x360 canvas right of the text column
         * (x 295..695 under the .56 mask), clear of the right and lower edge. */
        float face=rdss(art+0xf0),face_left=g2_left(art)+g2_left(picture)*face,face_top=g2_top(art)+g2_top(picture)*face;
        assert(fabsf(face-.8f)<.001f&&rdss(art+0xf4)==face&&fabsf(face_left-357.6f)<.01f&&fabsf(face_top-42.8f)<.01f);
        assert(face_left>695*.56f-55.2f&&face_left+350*face<640&&face_top+350*face<360);
        /* Native animation supplies PC coordinates after the final layout pass.
         * Preserve opaque vector components, and do not apply the old -320/-180 again. */
        float input[4]={149.6f,7,19,23};CPU animation=cpu;animation.rcx=mask;animation.rdx=(uintptr_t)input;
        fp_mobile_ui_position(&animation,position_original);
        assert(animation.rdx==(uintptr_t)input&&input[0]==149.6f&&input[1]==7);
        assert(fabsf(rdss(mask+0xc0)+55.2f)<.01f&&rdss(mask+0xc8)==19&&rdss(mask+0xcc)==23);
        /* Reproduce V4's late authored animation/flow positions with the new
         * pivots. All three nodes must return to one warning coordinate block. */
        const uint64_t moving[]={title,flow,body};const float old_positions[][2]={{609,212},{303,351.5f},{147,24}};
        for(unsigned i=0;i<3;++i){
            float raw[4]={old_positions[i][0],old_positions[i][1],11,13};CPU a=cpu;a.rcx=moving[i];a.rdx=(uintptr_t)raw;
            fp_mobile_ui_position(&a,position_original);assert(a.rdx==(uintptr_t)raw&&rdss(moving[i]+0xc8)==11&&rdss(moving[i]+0xcc)==13);
        }
        assert(fabsf(g2_ink_center(title)-495)<.01f&&g2_top(title)==170&&g2_left(flow)==300&&g2_top(flow)==270&&g2_left(body)==0&&g2_top(body)==0);
        assert(fabsf(g2_ink_center(title)-(g2_left(flow)+195))<.01f&&g2_left(choices)+135==g2_left(flow)+195);
    }
    memset(g2_native_replay,0,sizeof(g2_native_replay));
    /* A native animation can rewrite fields after our remembered 'after'
     * snapshot; owned fields must still restore on the next disabled pass. */
    wrss(art+0xc0,999);wrss(mask+0xf0,.7f);
    fixture_ui_fix("10000");fp_mobile_ui_before(&cpu);
    assert(rdss(banner+0xf0)==1&&rdss(banner+0xf4)==1&&!(rd32(tutorial+0x1e0)&2));
    assert(fabsf(rdss(mask+0xc0)+170.4f)<.01f&&rdss(mask+0xc4)==-173&&rdss(mask+0xf0)==1);
    assert(rdss(choices+0xc0)==443&&rdss(choices+0xc4)==396);
    assert(rdss(art+0xc0)==223&&rdss(art+0xc4)==-34&&rdss(art+0xf0)==1);
    assert(rdss(ornament+0xc0)==0&&rdss(ornament+0xf0)==1&&rdss(title_dot+0xc0)==895&&rdss(title_dot+0xf0)==-.99f);
    assert(rdss(body+0x210)==294&&rdss(body+0x214)==48&&rdss(body+0x3a0)==(baseline?16:17));
    fixture_ui_fix("");fp_mobile_ui_before(&cpu);scale=100;fp_mobile_ui_before(&cpu);
    assert(fabsf(rdss(mask+0xc0)-149.6f)<.01f&&rdss(mask+0xc4)==7&&rdss(mask+0xf0)==1);
    assert(rdss(art+0xc0)==223&&rdss(body+0x210)==294);
    /* A nonmodal announcement does not take tutorial priority, with or without Q29 sizing. */
    scale=200;wr32(root+0x1e0,rd32(root+0x1e0)|2);
    uint64_t announcement=n[38];g2_node(announcement,"EXT_NEWSFLASH_NOTIFICATION_PANEL",53038,UINT64_C(0x141D78A60),450,100);g2_child(screen,announcement);
    fp_mobile_ui_before(&cpu);assert(!(rd32(tutorial+0x1e0)&2));
    fixture_ui_fix("1000");fp_mobile_ui_before(&cpu);assert(!(rd32(tutorial+0x1e0)&2));
    fixture_ui_fix("");fp_mobile_ui_before(&cpu);wr32(announcement+0x1e0,rd32(announcement+0x1e0)|2);
    fp_mobile_ui_before(&cpu);assert(!(rd32(tutorial+0x1e0)&2));
    free(inactive);
    /* Tutorial clipping must be enabled on the existing scroll viewport, retain
     * unrelated flags, and restore on both kill switch and UI100. */
    wr64(screen+0x220,0);root=n[10];uint64_t pane=n[11];
    g2_node(root,"EXT_TUTORIAL_SUMMARY_PANEL",53010,UINT64_C(0x141D78A60),1280,720);
    g2_node(pane,"DESCRIPTION_SCROLL_PANE",53011,UINT64_C(0x141DA74C8),725,480);
    wr32(pane+0x1e0,0x200);g2_child(screen,root);g2_child(root,pane);
    scale=200;fp_mobile_ui_before(&cpu);assert(rd32(pane+0x1e0)==0x04000200&&rdss(pane+0x104)==480);
    fp_mobile_ui_before(&cpu);assert(rd32(pane+0x1e0)==0x04000200);
    fixture_ui_fix("800");fp_mobile_ui_before(&cpu);assert(rd32(pane+0x1e0)==0x200);
    fixture_ui_fix("");fp_mobile_ui_before(&cpu);scale=100;fp_mobile_ui_before(&cpu);assert(rd32(pane+0x1e0)==0x200);
    wr32(pane+0x1e0,0x04000200);scale=200;fp_mobile_ui_before(&cpu);
    fixture_ui_fix("800");fp_mobile_ui_before(&cpu);assert(rd32(pane+0x1e0)==0x04000200);
    fixture_ui_fix("");
    /* Intro body must not retain dilemma_column's independent enlargement. */
    wr64(screen+0x220,0);root=n[12];body=n[13];
    g2_node(root,"EXT_DILEMMA_PANEL",53012,UINT64_C(0x141D78A60),1280,720);
    g2_node(body,"DESCRIPTION_TEXT",53013,UINT64_C(0x141DED7D8),340,111);
    wrss(body+0xc0,212);wrss(body+0xc4,260.5f);wrss(body+0xf0,1.376f);wrss(body+0xf4,1.376f);
    g2_child(screen,root);g2_child(root,body);scale=200;fp_mobile_ui_before(&cpu);
    assert(g2_left(body)==200&&g2_top(body)==250&&rdss(body+0x210)==320&&rdss(body+0x100)==320&&rdss(body+0x214)==230&&rdss(body+0xf0)==1);
    fp_mobile_ui_before(&cpu);assert(g2_top(body)==250&&rdss(body+0xf0)==1);
    fixture_ui_fix("200");fp_mobile_ui_before(&cpu);assert(rdss(body+0x210)==340&&rdss(body+0x214)==111);
    fixture_ui_fix("");
    uint64_t ink=n[22];g2_node(ink,"SFX_MASK",54000,UINT64_C(0x141D796F8),64,64);g2_child(root,ink);
    wrss(ink+0xf0,.5f);wrss(ink+0xf4,.5f);wr8(ink+0x385,1);wr8(ink+0x383,1);wrss(ink+0x378,75);
    float matrix[16]={0};CPU paint=cpu;paint.rcx=ink;paint.rdx=(uintptr_t)matrix;
    expected_projection=75;expected_template_width=0;fp_mobile_ui_template(&paint,template_original);assert(rdss(ink+0x378)==75);
    fixture_ui_fix("200");expected_projection=atanf(tanf(75.f*(3.141592654f/360))/.5f)*(360/3.141592654f);
    fp_mobile_ui_template(&paint,template_original);assert(rdss(ink+0x378)==75);fixture_ui_fix("");
    /* Economy: actual V2 hierarchy and tight 80-unit Workforce slot. */
    wr64(screen+0x220,0);root=n[14];uint64_t header=n[15],caption=n[16],summary=n[17],gain=n[18],entry=n[19],tag=n[20],count=n[21];
    g2_node(root,"EXT_ECONOMY_PANEL",53014,UINT64_C(0x141D78A60),1280,720);
    g2_node(header,"WORKFORCE_HEADER_BUTTON",53015,UINT64_C(0x141D79F78),80,37);
    g2_node(caption,"workforce_column_text",53016,UINT64_C(0x141DED7D8),80,38);wrss(caption+0x3a0,21);wrss(caption+0x4d0,78.371f);
    g2_node(summary,"SUMMARY_PANEL",53017,UINT64_C(0x141D78A60),369,535);
    g2_node(gain,"GAIN_UPKEEP_LAYOUT",53018,UINT64_C(0x141DE0A48),139,119);
    g2_node(entry,"WOOD_GAIN_ELEMENT",53019,UINT64_C(0x141D78A60),139,52);
    g2_node(tag,"RESOURCE_TAG",53020,UINT64_C(0x141DED7D8),150,35);wrss(tag+0xc0,-6);wrss(tag+0xc4,2);wrss(tag+0x3a0,26.25f);
    g2_node(count,"COUNT_PER_DAY_TEXT",53021,UINT64_C(0x141DED7D8),133,29);wrss(count+0xc0,3);wrss(count+0xc4,22);
    g2_child(screen,root);g2_child(root,header);g2_child(header,caption);g2_child(root,summary);
    g2_child(summary,gain);g2_child(gain,entry);g2_child(entry,tag);g2_child(entry,count);
    fp_mobile_ui_before(&cpu);
    assert(rdss(caption+0xc0)==8&&rdss(caption+0x210)==64&&rdss(caption+0x100)==64&&rdss(caption+0x37c)==64&&rdss(caption+0x4d0)<=64.5f);
    assert(rdss(caption+0x3a0)<18&&rdss(caption+0xc0)+rdss(caption+0x4d0)<72.5f);
    g2_long_workforce=1;fp_mobile_ui_before(&cpu);
    assert(rd8(caption+0x384)&&rdss(caption+0x4d0)<=64.5f&&rdss(caption+0x4d4)<=38.5f);
    g2_long_workforce=0;
    assert(rdss(tag+0xc4)==-14&&rdss(tag+0xc4)+rdss(tag+0x214)+6<=rdss(count+0xc4));
    fixture_ui_fix("2020");fp_mobile_ui_before(&cpu);assert(rdss(caption+0xc0)==0&&rdss(caption+0x210)==80&&rdss(tag+0xc4)==2);
    fixture_ui_fix("");scale=100;fp_mobile_ui_before(&cpu);
    /* The movie draw ignores parent child-clipping. Fit the native video,
     * static fallback and decorative frame in a complete 210-unit row. */
    wr64(screen+0x220,0);root=n[23];pane=n[24];uint64_t layout=n[25],movement=n[26],frame=n[27],vp=n[28],vm=n[29],video=n[30],alternate=n[31];
    g2_node(root,"EXT_TUTORIAL_SUMMARY_PANEL",53023,UINT64_C(0x141D78A60),1280,720);
    g2_node(pane,"DESCRIPTION_SCROLL_PANE",53024,UINT64_C(0x141DA74C8),725,480);
    g2_node(layout,"DESCRIPTION_LAYOUT",53025,UINT64_C(0x141DE0A48),720,694);wrss(layout+0xc4,10);
    g2_node(movement,"CUSTOM_MOVEMENT",54001,UINT64_C(0x141D78A60),720,434);wrss(movement+0xc4,260);
    g2_node(frame,"Frame_Tall",54002,UINT64_C(0x141D78A60),733,274);wrss(frame+0xc0,-5);wrss(frame+0xc4,24);
    g2_node(vp,"VIDEO_PARENT",54003,UINT64_C(0x141D78A60),64,64);wrss(vp+0xc0,15);wrss(vp+0xc4,45);wrss(vp+0xf0,.72f);wrss(vp+0xf4,.72f);
    g2_node(vm,"VIDEO_MASK",54004,UINT64_C(0x141DA2AA8),944,304);
    g2_node(video,"VIDEO",54005,UINT64_C(0x141D78A60),944,304);
    g2_node(alternate,"ADDITIONAL_PIC",54006,UINT64_C(0x141DA2AA8),944,304);wrss(alternate+0xc0,16);wrss(alternate+0xc4,232);wrss(alternate+0xf0,.72f);wrss(alternate+0xf4,.72f);
    g2_child(screen,root);g2_child(root,pane);g2_child(pane,layout);g2_child(layout,movement);g2_child(movement,frame);
    g2_child(movement,vp);g2_child(vp,vm);g2_child(vm,video);g2_child(movement,alternate);
    scale=200;fp_mobile_ui_before(&cpu);
    assert(rdss(movement+0x104)==210&&rdss(vp+0xc0)==124&&rdss(vp+0xf0)==.5f);
    assert(10+260+g2_top(vp)+rdss(video+0x104)*rdss(vp+0xf4)<rdss(pane+0x104));
    assert(10+260+g2_top(alternate)+rdss(alternate+0x104)*rdss(alternate+0xf4)<rdss(pane+0x104));
    assert(10+260+g2_top(frame)+rdss(frame+0x104)*rdss(frame+0xf4)<rdss(pane+0x104));
    fixture_ui_fix("800");fp_mobile_ui_before(&cpu);assert(rdss(movement+0x104)==434&&rdss(vp+0xf0)==.72f&&rdss(alternate+0xc4)==232);
    fixture_ui_fix("");scale=100;fp_mobile_ui_before(&cpu);g2_deferred_fixture=0;
    /* City setup/rebuild: inject the unfinished child only after the generic
     * before hook. The g2 after-layout pass must make no game calls on it. */
    _Alignas(16) unsigned char rebuilding[4][0x600];
    for(unsigned variant=0;variant<12;++variant){
        memset(rebuilding,0,sizeof(rebuilding));
        uint64_t rs=(uintptr_t)rebuilding[0],rr=(uintptr_t)rebuilding[1],rh=(uintptr_t)rebuilding[2],bad=(uintptr_t)rebuilding[3];
        g2_node(rs,"",56000+variant*4,UINT64_C(0x141D7B0B0),640,360);
        g2_node(rr,"EXT_DILEMMA_SMALL_PANEL",56001+variant*4,UINT64_C(0x141D78A60),640,360);
        g2_node(rh,"MAIN",56002+variant*4,UINT64_C(0x141D78A60),80,38);
        g2_node(bad,"TITLE_TEXT",56003+variant*4,UINT64_C(0x141DED7D8),80,38);
        g2_child(rs,rr);g2_child(rr,rh);cpu.rcx=rs;scale=200;g2_forbid_size_consumer=1;
        g2_before_native(&cpu);
        g2_child(rh,bad);
        if(variant==0)wr64(bad,GVA(0x141D00000)); /* matching name, non-widget type */
        if(variant==1)wr32(bad+0x1e4,0);          /* not assigned an identity yet */
        if(variant==2)wr8(bad+0x27c,1);          /* destruction pending */
        if(variant==3)wr32(bad+0x30,2);          /* closing paint state */
        if(variant==4)wr32(bad+0x278,UINT32_MAX); /* dead command reference count */
        if(variant==5)wrss(bad+0x100,NAN);       /* unfinished geometry */
        if(variant==6)wr64(bad+0x230,rs);        /* detached/reparented child */
        if(variant==7)wr64(bad,0);              /* vtable not constructed */
        if(variant==8)wr8(bad+0x40e,1);          /* native text rebuild in progress */
        if(variant==9)wr8(rs+0x2d5,1);           /* owner screen closing */
        if(variant==10)wr32(rs+0x1e4,99999);     /* owner replaced during native update */
        unsigned sizes=resize_calls,positions=position_calls,fonts=message_wrap_calls;
        fp_mobile_ui_after(&cpu,rs);g2_forbid_size_consumer=0;
        if(variant<11){
            assert(resize_calls==sizes&&position_calls==positions&&message_wrap_calls==fonts);
            assert(rdss(bad+0x210)==80&&rdss(bad+0x3a0)==14);
        }else assert(rdss(bad+0x210)==400&&rdss(bad+0x3a0)==34&&fabsf(g2_ink_center(bad)-495)<.01f);
    }
    printf("{\"g2_readability\":true,\"warning_animation_and_pivots\":true,\"tutorial_clipping_restore\":true,\"economy_separation\":true,\"deferred_setters\":true,\"movie_containment\":true,\"story_mask_projection\":true,\"setup_lifecycle_guards\":true,\"no_synchronous_size_consumer\":true,\"post_layout_direct_writes\":true}\n");
}
#undef fp_mobile_ui_before
