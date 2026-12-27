/* Replay decoded SHOW_COMMENT keys through the host's native setter doubles.
 * The in-between samples are geometric probes, not a replacement easing curve. */
enum { R_CARD,R_WRAP,R_BG,R_HUE,R_LEFT,R_CENTER,R_RIGHT,R_CLIP,R_ANIM,R_NAME,R_TEXT,R_MASK,R_PORTRAIT,R_BUTTON,R_COUNT };
static void resident_node(uint64_t node,uint64_t parent,uint64_t type,const char *name,uint32_t id,
                          float x,float y,float w,float h,float zoom){
    wr64(node,GVA(type));wr64(node+0x1d8,(uintptr_t)name);wr32(node+0x1e4,id);
    wrss(node+0xc0,x);wrss(node+0xc4,y);wrss(node+0xcc,1);
    wrss(node+0x100,w);wrss(node+0x104,h);wrss(node+0x210,w);wrss(node+0x214,h);
    wrss(node+0xf0,zoom);wrss(node+0xf4,zoom);
    if(parent){
        wr64(node+0x230,parent);wr64(node+0x240,rd64(parent+0x220));wr64(parent+0x220,node);
    }
}
static void resident_card(unsigned char storage[R_COUNT][0x600],uint64_t nodes[R_COUNT],uint32_t id){
    const struct { const char *name;unsigned parent;float x,y,w,h,zoom;uint64_t type; } recipe[R_COUNT]={
        {"COMMENT_PANEL",0,117,35,277.5f,60.9f,.87f,0x141D78A60},
        {"",R_CARD,45,24,200,32,1,0x141D78A60},
        {"bg",R_WRAP,-44,-15,365.026f,54.363f,.90f,0x141D78A60},
        {"bg_hue",R_BG,0,0,365.026f,53.12f,1,0x141D78A60},
        {"left_side",R_HUE,-7,-2,67,58.41f,1,0x141DA2AA8},
        {"center",R_HUE,60,-2,245,58.41f,1,0x141DA2AA8},
        {"right_side",R_HUE,305,-2,67,58.41f,1,0x141DA2AA8},
        {"text_clip",R_WRAP,-8,-15,292,48,1,0x141DA2AA8},
        {"text_anim",R_CLIP,-15,2,188,52,1,0x141D78A60},
        {"TEXT_NAME",R_ANIM,36,2,148.78f,12,1,0x141DED7D8},
        {"TEXT_COMMENT",R_ANIM,36,15,267,28,1,0x141DED7D8},
        {"portrait_mask",R_WRAP,-44,-31,64,64,1,0x141DA2AA8},
        {"PORTRAIT",R_MASK,0,6,57,57,1,0x141DA2AA8},
        {"MAIN_BUTTON",R_WRAP,1,11,286.72f,46.08f,1,0x141D79F78},
    };
    for(unsigned i=0;i<R_COUNT;++i){
        nodes[i]=(uintptr_t)storage[i];
        resident_node(nodes[i],i?nodes[recipe[i].parent]:0,recipe[i].type,recipe[i].name,id+i,
                      recipe[i].x,recipe[i].y,recipe[i].w,recipe[i].h,recipe[i].zoom);
    }
    /* Model the centred card origin inferred from the UI200 phone projection.
     * Position keys themselves stay unchanged throughout the replay. */
    wrss(nodes[R_CARD]+0xd0,-277.5f/2);wrss(nodes[R_CARD]+0xd4,-60.9f/2);
}
static void resident_near(float actual,float expected){assert(fabsf(actual-expected)<.015f);}
static void resident_xy(const CPU *cpu,uint64_t node,float x,float y){
    CPU c=*cpu;float xy[4]={x,y,0,1};c.rcx=node;c.rdx=(uintptr_t)xy;
    dispatch(&c,UINT64_C(0x140F99F00));
}
static void resident_keys(const CPU *cpu,const uint64_t n[R_COUNT],float y,float x,float width){
    resident_xy(cpu,n[R_CARD],117,y);resident_xy(cpu,n[R_ANIM],x,2);
    CPU c=*cpu;float size[4]={width,54.363f,0,0};c.rcx=n[R_BG];c.rdx=(uintptr_t)size;
    dispatch(&c,UINT64_C(0x140EC4C70));dispatch(&c,UINT64_C(0x140F99FB0));
}
static void resident_sample(const uint64_t n[R_COUNT],const float frame_box[4],float y,float x,float width){
    resident_near(rdss(n[R_CARD]+0xc0),117);resident_near(rdss(n[R_CARD]+0xc4),y);
    resident_near(rdss(n[R_ANIM]+0xc0),x);resident_near(rdss(n[R_ANIM]+0xc4),2);
    resident_near(rdss(n[R_BG]+0x100),width);resident_near(rdss(n[R_BG]+0x210),width);
    const float cs=.87f*1.10f;
    float card[4],back[4],clip[4],text[4],portrait[4],button[4],centre[4],right[4];
    g1_r2_rect(n[R_CARD],card);g1_r2_rect(n[R_BG],back);g1_r2_rect(n[R_CLIP],clip);
    g1_r2_rect(n[R_TEXT],text);g1_r2_rect(n[R_PORTRAIT],portrait);g1_r2_rect(n[R_BUTTON],button);
    g1_r2_rect(n[R_CENTER],centre);g1_r2_rect(n[R_RIGHT],right);
    resident_near(card[0],frame_box[0]+117*1.10f-138.75f*cs);
    resident_near(card[1],frame_box[1]+y*1.10f-30.45f*cs);
    resident_near(back[0],card[0]+cs);resident_near(back[1],card[1]+9*cs);
    resident_near(back[2],.90f*cs*width);resident_near(centre[0],back[0]+60*.90f*cs);
    resident_near(button[0],card[0]+46*cs);resident_near(button[1],card[1]+35*cs);
    assert(button[0]+button[2]<=628&&button[1]+button[3]<=360);
    resident_near(text[0],clip[0]+(x+36)*cs);resident_near(text[1],clip[1]+17*cs);
    if(x==-15){
        assert(text[0]>=clip[0]&&text[0]+text[2]<clip[0]+clip[2]);
        assert(text[1]+text[3]<clip[1]+clip[3]);
        assert(portrait[0]+portrait[2]<=text[0]+.015f);
        assert(back[0]>=0&&back[0]+back[2]<640&&back[1]>=0&&back[1]+back[3]<360);
        assert(right[0]+right[2]<=628&&right[1]+right[3]<=360);
    }
}
static void check_resident_motion(const CPU *caller){
    static _Alignas(16) unsigned char storage[7][0x600],cards[2][R_COUNT][0x600];
    memset(storage,0,sizeof(storage));memset(cards,0,sizeof(cards));
    uint64_t screen=(uintptr_t)storage[0],panel=(uintptr_t)storage[4],shell=(uintptr_t)storage[5],frame=(uintptr_t)storage[6];
    resident_node(screen,0,0x141D7B0B0,"",152000,0,0,1280,720,1);
    const char *path[]={"FRAME","HUD","BOTTOM","Bottom_Panel"};
    for(unsigned i=0;i<4;++i)
        resident_node((uintptr_t)storage[i+1],(uintptr_t)storage[i],0x141D78A60,path[i],152001+i,0,0,100,60,1);
    resident_node(shell,panel,0x141D78A60,"EXT_SOCIAL_COMMENTS_PANEL",152005,35,14,600,130,.75f);
    resident_node(frame,shell,0x141D78A60,"FRAME",152006,11,7,252,337,1);
    wr32(shell+0x1e0,2);wrss(frame+0xd0,-126);wrss(frame+0xd4,-168.5f);wr32(frame+0x138,1);wr32(frame+0x13c,8);
    unsigned initial_scale=scale;scale=200;fixture_ui_fix("");
    CPU cpu=*caller;cpu.rcx=screen;test_milliseconds+=100;
    fp_mobile_ui_before(&cpu);
    float docked[4];g1_r2_rect(frame,docked);resident_near(docked[2],252*1.10f);
    resident_near(docked[0],628-292*1.10f);resident_near(docked[1],355-131*1.10f);
    resident_near(rdss(shell+0xc0),35);resident_near(rdss(shell+0xf0),.75f);
    assert((rd32(shell+0x1e0)&2)&&rd32(frame+0x138)==1&&rd32(frame+0x13c)==8);
    /* Native reveals the previously hidden shell and moves its origin this frame. */
    wr32(shell+0x1e0,0);resident_xy(&cpu,shell,148,-21);wrss(frame+0xd0,-83);
    fp_mobile_ui_after(&cpu,screen);
    float moved[4];g1_r2_rect(frame,moved);
    resident_near(moved[0],docked[0]);resident_near(moved[1],docked[1]);
    resident_near(rdss(shell+0xc0),148);resident_near(rdss(frame+0xd0),-83);

    uint64_t a[R_COUNT],b[R_COUNT];resident_card(cards[0],a,152016);resident_card(cards[1],b,152032);
    wr64(frame+0x220,a[R_CARD]);wr64(a[R_CARD]+0x230,frame);
    float last_y=86,last_x=-188,last_w=156.975f;
    resident_keys(&cpu,a,last_y,last_x,last_w);
    const float phases[]={0,.5f,.995f,1,1};
    for(unsigned i=0;i<sizeof(phases)/sizeof(*phases);++i){
        test_milliseconds+=100;fp_mobile_ui_before(&cpu);
        resident_sample(a,docked,last_y,last_x,last_w);
        float t=phases[i];last_y=86-60*t;last_x=-188+173*t;last_w=156.975f+(365.026f-156.975f)*t;
        resident_keys(&cpu,a,last_y,last_x,last_w);
        resident_sample(a,docked,last_y,last_x,last_w);
        fp_mobile_ui_after(&cpu,screen);resident_sample(a,docked,last_y,last_x,last_w);
    }
    /* Probe visible edges, not just the virtual 640-wide canvas. On the
     * 512x228 reference the emblem ends at y132 and buttons start at y183. */
    const float aspects[]={1.6f,16.f/9.f,2424.f/1080};
    float previous_aspect=test_display_aspect;
    for(unsigned i=0;i<3;i++){
        test_display_aspect=aspects[i];test_milliseconds+=100;
        fp_mobile_ui_before(&cpu);fp_mobile_ui_after(&cpu,screen);
        float left[4],right[4],button[4],portrait[4],box[4];
        float inset=fmaxf(0,(640-360*aspects[i])/2);
        g1_r2_rect(frame,box);g1_r2_rect(a[R_LEFT],left);g1_r2_rect(a[R_RIGHT],right);
        g1_r2_rect(a[R_PORTRAIT],portrait);g1_r2_rect(a[R_BUTTON],button);
        assert(left[0]>=inset+230&&right[0]+right[2]<=628-inset);
        assert(portrait[1]>209&&right[1]+right[3]<288);
        assert(button[0]+button[2]<=628-inset&&button[1]+button[3]<289);
        resident_keys(&cpu,a,86,-188,156.975f);resident_sample(a,box,86,-188,156.975f);
        resident_keys(&cpu,a,26,-15,365.026f);
    }
    test_display_aspect=previous_aspect;
    /* Index 0 enters while the older card rests higher (authored y - row step).
     * Changing the visible sibling count must not resize or reassign either card's slot. */
    wr64(frame+0x220,b[R_CARD]);wr64(b[R_CARD]+0x230,frame);wr64(b[R_CARD]+0x240,a[R_CARD]);
    resident_keys(&cpu,b,86,-188,156.975f);
    test_milliseconds+=100;fp_mobile_ui_before(&cpu);
    resident_sample(a,docked,26,-15,365.026f);resident_sample(b,docked,86,-188,156.975f);
    resident_xy(&cpu,a[R_CARD],117,35-60.9f);resident_keys(&cpu,b,26,-15,365.026f);
    fp_mobile_ui_after(&cpu,screen);
    resident_sample(a,docked,35-60.9f,-15,365.026f);resident_sample(b,docked,26,-15,365.026f);
    test_milliseconds+=100;fp_mobile_ui_before(&cpu);
    resident_sample(a,docked,35-60.9f,-15,365.026f);fp_mobile_ui_after(&cpu,screen);
    wr64(b[R_CARD]+0x240,0);wr64(a[R_CARD]+0x230,0);
    test_milliseconds+=100;fp_mobile_ui_before(&cpu);fp_mobile_ui_after(&cpu,screen);
    wr64(frame+0x220,a[R_CARD]);wr64(a[R_CARD]+0x230,frame);wr64(a[R_CARD]+0x240,b[R_CARD]);
    resident_keys(&cpu,a,86,-188,156.975f);
    test_milliseconds+=100;fp_mobile_ui_before(&cpu);
    resident_sample(a,docked,86,-188,156.975f);fp_mobile_ui_after(&cpu,screen);
    /* The recycled instance must also survive the last native key and the
     * first idle layout, not merely start at the correct entrance point. */
    for(unsigned i=1;i<sizeof(phases)/sizeof(*phases);++i){
        float t=phases[i],y=86-60*t,x=-188+173*t,w=156.975f+(365.026f-156.975f)*t;
        test_milliseconds+=100;fp_mobile_ui_before(&cpu);
        if(t!=phases[i-1])resident_keys(&cpu,a,y,x,w);
        resident_sample(a,docked,y,x,w);fp_mobile_ui_after(&cpu,screen);
        resident_sample(a,docked,y,x,w);resident_sample(b,docked,26,-15,365.026f);
    }

    /* No saved card/text_anim pose or bg size can overwrite these native keys on release. */
    resident_keys(&cpu,a,52,-90,242);scale=100;test_milliseconds+=100;
    fp_mobile_ui_before(&cpu);fp_mobile_ui_after(&cpu,screen);
    resident_near(rdss(frame+0xc0),11);resident_near(rdss(frame+0xc4),7);resident_near(rdss(frame+0xf0),1);
    assert(rd32(frame+0x138)==1&&rd32(frame+0x13c)==8);
    resident_near(rdss(a[R_CARD]+0xc4),52);resident_near(rdss(a[R_ANIM]+0xc0),-90);resident_near(rdss(a[R_BG]+0x100),242);

    /* Absorb new native position and scale even while enabled. The native size,
     * pivot and dock must survive releasing a shell while it is hidden. */
    scale=200;test_milliseconds+=100;fp_mobile_ui_before(&cpu);
    wrss(frame+0xc0,19);wrss(frame+0xc4,17);wrss(frame+0xf0,.8f);wrss(frame+0xf4,.9f);
    wrss(frame+0xd4,-144);wrss(frame+0x100,248);wrss(frame+0x210,248);wrss(frame+0x104,288);wrss(frame+0x214,288);
    fp_mobile_ui_after(&cpu,screen);g1_r2_rect(frame,moved);
    resident_near(moved[0],docked[0]);resident_near(moved[1],docked[1]);
    wr32(shell+0x1e0,2);scale=100;test_milliseconds+=100;fp_mobile_ui_before(&cpu);fp_mobile_ui_after(&cpu,screen);
    resident_near(rdss(frame+0xc0),19);resident_near(rdss(frame+0xc4),17);
    resident_near(rdss(frame+0xf0),.8f);resident_near(rdss(frame+0xf4),.9f);
    resident_near(rdss(frame+0xd4),-144);resident_near(rdss(frame+0x100),248);resident_near(rdss(frame+0x210),248);
    resident_near(rdss(frame+0x104),288);resident_near(rdss(frame+0x214),288);
    assert((rd32(shell+0x1e0)&2)&&rd32(frame+0x138)==1&&rd32(frame+0x13c)==8);
    scale=initial_scale;fp_mobile_ui_scale();
    puts("{\"resident_motion_replay\":true}");
}
