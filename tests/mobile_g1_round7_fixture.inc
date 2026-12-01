/* V7: the output paragraph retained either (49,-86) or (104,-20),
 * overlapping the upper rows or the right frame. Replay both live and queued. */
static _Alignas(16) unsigned char g1_r7_storage[32][0x600];
static unsigned g1_r7_count;
static uint64_t g1_r7_node(uint64_t parent,const char *name,uint64_t type,float x,float y,float w,float h){
    unsigned i=g1_r7_count++;assert(i<32);uint64_t n=(uintptr_t)g1_r7_storage[i];memset((void*)(uintptr_t)n,0,0x600);
    wr64(n,GVA(type));wr64(n+0x1d8,(uintptr_t)name);wr32(n+0x1e4,116200+i);
    wrss(n+0xc0,x);wrss(n+0xc4,y);wrss(n+0xf0,1);wrss(n+0xf4,1);
    wrss(n+0x100,w);wrss(n+0x104,h);wrss(n+0x210,w);wrss(n+0x214,h);
    if(type==0x141DED7D8){wrss(n+0x37c,w);wrss(n+0x3a0,12);wrss(n+0x4d0,w*.75f);wrss(n+0x4d4,h);}
    if(parent){wr64(n+0x230,parent);wr64(n+0x240,rd64(parent+0x220));wr64(parent+0x220,n);}
    return n;
}
static void check_g1_round7(const CPU *caller){
    unsigned original_scale=scale;CPU cpu=*caller;g1_r7_count=0;fixture_ui_fix("");scale=200;
    const uint64_t element=0x141D78A60,flow=0x141DE0A48,text=0x141DED7D8;
    uint64_t screen=g1_r7_node(0,"",0x141D7B0B0,0,0,1280,720);
    uint64_t root=g1_r7_node(screen,"EXT_TECHNOLOGY_PANEL",element,0,0,1280,720);
    uint64_t anim=g1_r7_node(root,"ANI",element,0,0,1280,720);
    uint64_t tp=g1_r7_node(anim,"TECHTREE_PARENT",element,0,0,1280,720);
    uint64_t detail=g1_r7_node(tp,"DETAILS_WINDOW",element,364.914f,44,317,315);
    uint64_t main=g1_r7_node(detail,"MAIN_LAYOUT",flow,0,0,317,520);
    uint64_t info=g1_r7_node(main,"INFO_PANE_LAYOUT",flow,0,0,317,303);
    uint64_t description=g1_r7_node(info,"DESCRIPTION_LAYOUT",flow,0,6,317,65);
    uint64_t upper=g1_r7_node(description,"TECH_DESCRIPTION",text,40,35,237,20);
    wrss(upper+0x3a0,20);wrss(upper+0x4d0,222.777f);
    uint64_t costs=g1_r7_node(info,"COSTS_LAYOUT",flow,0,76,289,59);
    uint64_t resources=g1_r7_node(costs,"RESOURCES_COST_LAYOUT",flow,10,0,269,23);
    uint64_t wood=g1_r7_node(resources,"ITEM",element,107.5f,0,54,23);
    uint64_t research_count=g1_r7_node(wood,"COUNT",text,20,1,29.143f,18);
    wrss(research_count+0x3a0,18);wrss(research_count+0x4d0,14.634f);
    uint64_t time=g1_r7_node(costs,"COST_TIME",text,16,28,215.2f,12);wrss(time+0x4d0,164.213f);
    uint64_t output=g1_r7_node(info,"OUTPUT_LAYOUT",flow,0,140,288,111);
    uint64_t building=g1_r7_node(output,"BUILDING_ENTRY",flow,20,5,248,101);
    uint64_t entry=g1_r7_node(building,"ENTRY_LAYOUT",flow,46,-4,202,105);
    uint64_t heading=g1_r7_node(entry,"NAME_TEXT",text,0,0,161.6f,12);wrss(heading+0x4d0,47.418f);
    uint64_t prose=g1_r7_node(entry,"DESCRIPTION_TEXT",text,49.012f,-85.673f,210,48);
    wrss(prose+0xf0,5.f/6);wrss(prose+0xf4,5.f/6);wrss(prose+0x4d0,191.924f);
    uint64_t build_cost=g1_r7_node(entry,"BUILDING_COST_LAYOUT",flow,0,76,156,28);
    uint64_t item=g1_r7_node(build_cost,"ITEM",element,0,3,40,18);
    uint64_t count=g1_r7_node(item,"COUNT",text,20,1,16,10);wrss(count+0x3a0,10);wrss(count+0x4d0,8.308f);
    uint64_t bottom=g1_r7_node(anim,"bottom",element,0,318,64,64);
    uint64_t progress=g1_r7_node(bottom,"TOTAL_PROGRESS",text,577.586f,4.8f,200,30);
    wrss(progress+0xd0,-100);wrss(progress+0xd4,-15);wrss(progress+0xf0,.72f);wrss(progress+0xf4,.72f);
    wrss(progress+0x3a0,11);wrss(progress+0x4d0,101.15f);
    const float displaced[][2]={{49.012f,-85.673f},{103.546f,-20.295f},{49.012f,-85.673f}};
    cpu.rcx=screen;
    for(unsigned pass=0;pass<3;++pass){
        /* A longer native measurement must fit the same lane without crossing
         * construction costs; the V7 48-high paragraph keeps font12 at scale1. */
        wrss(prose+0xc0,displaced[pass][0]);wrss(prose+0xc4,displaced[pass][1]);wrss(prose+0x4d4,pass==1?96:48);
        test_milliseconds+=100;fp_mobile_ui_before(&cpu);
        float card[4],body[4],title[4],cost[4],intro[4],price[4],clock[4];
        g1_r2_rect(detail,card);g1_r2_rect(prose,body);g1_r2_rect(heading,title);g1_r2_rect(count,cost);
        g1_r2_rect(upper,intro);g1_r2_rect(research_count,price);g1_r2_rect(time,clock);
        float footer[4];g1_r2_rect(progress,footer);
        assert(fabsf(footer[0]-204)<.01f&&fabsf(footer[1]-322)<.01f&&footer[0]+footer[2]<card[0]-20);
        assert(rdss(progress+0x3a0)==11&&rdss(progress+0xf0)==.72f&&rdss(progress+0x100)==200&&rdss(progress+0x104)==30);
        float old_footer[4]={577.586f,4.8f,9,1};CPU late_footer=cpu;
        late_footer.rcx=progress;late_footer.rdx=(uintptr_t)old_footer;fp_mobile_ui_position(&late_footer,position_original);
        g1_r2_rect(progress,footer);assert(fabsf(footer[0]-204)<.01f&&fabsf(footer[1]-322)<.01f);
        assert(fabsf(rdss(prose+0xc0))<.01f&&fabsf(rdss(prose+0xc4)-20)<.01f);
        assert(body[0]>=card[0]+16*.787f&&body[0]+body[2]<=card[0]+card[2]-16*.787f);
        assert(title[1]+title[3]+4.9f*.787f<=body[1]);
        assert(intro[1]+intro[3]<title[1]&&price[1]+price[3]<title[1]&&clock[1]+clock[3]<title[1]);
        assert(body[1]+body[3]+11.9f*.787f<=cost[1]);
        assert(rdss(prose+0x4d4)*rdss(prose+0xf4)<=48.01f&&rdss(prose+0x3a0)==12);
        if(pass!=1)assert(fabsf(rdss(prose+0xf4)-1)<.001f);
        for(unsigned late=0;late<2;++late){
            float position[4]={displaced[late][0],displaced[late][1],9,1};CPU queued=cpu;
            queued.rcx=prose;queued.rdx=(uintptr_t)position;fp_mobile_ui_position(&queued,position_original);
            g1_r2_rect(prose,body);assert(body[0]>=card[0]+16*.787f&&body[0]+body[2]<=card[0]+card[2]-16*.787f);
            assert(title[1]+title[3]+4.9f*.787f<=body[1]&&body[1]+body[3]+11.9f*.787f<=cost[1]);
            assert(rdss(prose+0xc8)==9);
        }
    }
    fixture_ui_fix("1000000");fp_mobile_ui_before(&cpu);
    assert(fabsf(rdss(prose+0xc0)-49.012f)<.01f&&fabsf(rdss(prose+0xc4)+85.673f)<.01f);
    assert(fabsf(rdss(prose+0xf0)-5.f/6)<.001f&&rdss(prose+0x37c)==210);
    fixture_ui_fix("");fp_mobile_ui_before(&cpu);assert(fabsf(rdss(prose+0xc4)-20)<.01f);
    scale=100;fp_mobile_ui_before(&cpu);assert(fabsf(rdss(prose+0xc4)+85.673f)<.01f);
    scale=original_scale;fp_mobile_ui_scale();
    puts("{\"g1_round7\":true,\"v7_paragraph_offsets\":true,\"output_row_separation\":true,\"measured_width_height\":true,\"late_paragraph_position\":true,\"restore\":true}");
}
