/* F1: native glyph measurements are mocked; production layout and quad dispatch
 * are exercised. No locale-specific widths enter the production algorithm. */
static void check_f1_layout(const CPU *caller){
    _Alignas(16) unsigned char storage[5][0x600]={0};uint64_t n[5];
    for(unsigned i=0;i<5;++i)n[i]=(uintptr_t)storage[i];
    CPU cpu=*caller;cpu.rcx=n[0];
    const char *buttons[]={"NAME_HEADER_BUTTON","WORKFORCE_HEADER_BUTTON","STATUS_HEADER_BUTTON",
        "EFFICIENCY_HEADER_BUTTON","DAILY_GAIN_HEADER_BUTTON","PATIENTS_HEADER_BUTTON",
        "INHABITANTS_HEADER_BUTTON","TEMPERATURE_HEADER_BUTTON"};
    const char *captions[]={"name_column_text","workforce_column_text","status_column_text",
        "efficency_column_text","dailygain_column_text","patients_column_text",
        "inhabitants_column_text","temperature_column_text"};
    const float widths[]={129,80,155,122,75,75,80,111.75f};
    /* Six tab templates, every shipped header type, short/long/wide glyph runs.
     * 120.318/21 reproduces the captured RU Health efficiency measurement. */
    for(unsigned tab=0;tab<6;++tab)for(unsigned col=0;col<8;++col)for(unsigned run=0;run<4;++run){
        memset(storage,0,sizeof(storage));
        g2_node(n[0],"",150000,UINT64_C(0x141D7B0B0),640,360);
        g2_node(n[1],"EXT_ECONOMY_PANEL",150001,UINT64_C(0x141D78A60),1280,720);
        g2_node(n[2],buttons[col],150002,UINT64_C(0x141D79F78),widths[col],37);
        g2_node(n[3],captions[col],150003,UINT64_C(0x141DED7D8),widths[col],38);
        wrss(n[3]+0x3a0,21);f1_header_em=run==0?2:run==1?120.318f/21:run==2?12:24;
        wrss(n[3]+0x4d0,21*f1_header_em);wrss(n[3]+0x4d4,23.1f);
        g2_child(n[0],n[1]);g2_child(n[1],n[2]);g2_child(n[2],n[3]);
        /* Fresh IDs per iteration prevent the fixture's stack reuse from
         * impersonating a live widget carrying another translation's baseline. */
        for(unsigned i=0;i<4;++i)wr32(n[i]+0x1e4,150000+i+(tab*32+col*4+run)*8);
        wr32(n[3]+0x1e4,150003); /* measurement mock identity */
        scale=200;fixture_ui_fix("2000");g2_frame(&cpu);
        assert(g2_left(n[3])>=8&&g2_left(n[3])+rdss(n[3]+0x4d0)<=widths[col]-8+.001f);
        assert(rdss(n[3]+0x4d4)<=38&&rdss(n[3]+0x37c)==widths[col]-16);
        float fitted=rdss(n[3]+0x3a0);g2_frame(&cpu);assert(rdss(n[3]+0x3a0)==fitted);
        fixture_ui_fix("2020");g2_frame(&cpu);
        assert(rdss(n[3]+0xc0)==0&&rdss(n[3]+0x100)==widths[col]&&rdss(n[3]+0x3a0)==21);
        fixture_ui_fix("2000");g2_frame(&cpu);scale=100;g2_frame(&cpu);
        assert(rdss(n[3]+0xc0)==0&&rdss(n[3]+0x100)==widths[col]&&rdss(n[3]+0x3a0)==21);
    }
    memset(storage,0,sizeof(storage));
    g2_node(n[0],"",160000,UINT64_C(0x141D7B0B0),640,360);
    g2_node(n[1],"EXT_DILEMMA_SMALL_PANEL",160001,UINT64_C(0x141D78A60),1280,720);
    g2_node(n[2],"SFX_MASK",160002,UINT64_C(0x141D796F8),0,0);
    g2_node(n[3],"MAIN",160003,UINT64_C(0x141D796F8),0,0);
    g2_node(n[4],"under_text_darken_texture",160004,UINT64_C(0x141DA2AA8),860,490);
    g2_child(n[0],n[1]);g2_child(n[1],n[2]);g2_child(n[2],n[3]);
    g2_child(n[3],n[4]);wr64(n[4]+0x168,n[3]);wr64(n[3]+0x168,n[2]);wr64(n[2]+0x168,n[1]);
    for(unsigned i=1;i<=4;++i)wrss(n[i]+0x12c,1);
    _Alignas(16) float matrix[16]={.56f,0,0,0,0,.56f,0,0,0,0,1,0,-55.2f,-18.8f,0,1};
    float color[4]={1,1,1,1};CPU draw=cpu;draw.rcx=n[4];draw.rdx=(uintptr_t)matrix;draw.r8=(uintptr_t)color;
    scale=200;fixture_ui_fix("");g2_frame(&cpu);unsigned before=f1_backing_calls;
    fp_mobile_ui_backing(&draw);assert(f1_backing_calls==before+1);
    CPU saved=draw;fp_mobile_ui_backing(&draw);assert(!memcmp(&draw,&saved,sizeof(draw)));
    assert(fabsf(f1_backing_matrix[12]-(270*.56f-55.2f))<.001f);
    assert(fabsf(f1_backing_matrix[13]-(110*.56f-18.8f))<.001f);
    /* Project every corner of the relocated subtitle/title/body through the
     * SAME inherited transform; compare against the quad actually dispatched. */
    const float corners[][2]={{295,130},{695,162},{295,170},{695,242},{300,270},{690,470}};
    for(unsigned i=0;i<sizeof(corners)/sizeof(*corners);++i){
        float x=matrix[12]+corners[i][0]*matrix[0],y=matrix[13]+corners[i][1]*matrix[5];
        assert(x>f1_backing_matrix[12]&&x<f1_backing_matrix[12]+450*f1_backing_matrix[0]);
        assert(y>f1_backing_matrix[13]&&y<f1_backing_matrix[13]+405*f1_backing_matrix[5]);
    }
    assert(fabsf(f1_backing_color[3]-.9f)<.001f);
    color[3]=.5f;fp_mobile_ui_backing(&draw);assert(fabsf(f1_backing_color[3]-.45f)<.001f);color[3]=1;
    fixture_ui_fix("40");g2_frame(&cpu);before=f1_backing_calls;fp_mobile_ui_backing(&draw);assert(f1_backing_calls==before);
    fixture_ui_fix("20");g2_frame(&cpu);fp_mobile_ui_backing(&draw);assert(f1_backing_calls==before+1);
    scale=100;g2_frame(&cpu);before=f1_backing_calls;fp_mobile_ui_backing(&draw);assert(f1_backing_calls==before);
    scale=200;fixture_ui_fix("");g2_frame(&cpu);
    wr32(n[3]+0x30,2);fp_mobile_ui_backing(&draw);assert(f1_backing_calls==before);wr32(n[3]+0x30,0);
    color[3]=0;fp_mobile_ui_backing(&draw);assert(f1_backing_calls==before);color[3]=1;
    wr64(n[1]+0x1d8,(uintptr_t)"EXT_MESSAGE_PANEL");fp_mobile_ui_backing(&draw);assert(f1_backing_calls==before);
    fixture_ui_fix("");scale=100;g2_frame(&cpu);
    /* The flat rectangle above is an option (bit 8). The shipped default, which every later check sees, stretches the
     * authored darkening behind title, description and choices instead. */
    assert(setenv("debug.fp.dilemma","",1)==0);test_milliseconds+=1000;
    wr64(n[1]+0x1d8,(uintptr_t)"EXT_DILEMMA_SMALL_PANEL");scale=200;g2_frame(&cpu);
    before=f1_backing_calls;fp_mobile_ui_backing(&draw);assert(f1_backing_calls==before);
    assert(g2_left(n[4])==85&&g2_top(n[4])==60&&rdss(n[4]+0x100)==820&&rdss(n[4]+0x104)==660);
    scale=100;g2_frame(&cpu);
    puts("{\"f1_economy_header_cases\":192,\"f1_narrative_quad\":true,\"f1_disable_and_ui100_restore\":true}");
}
