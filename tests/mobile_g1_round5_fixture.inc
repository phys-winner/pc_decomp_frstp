/* V5: actual Help-owned footer must paint before every detailed control;
 * displaced/late queued research-time and output-heading positions must fit. */
static _Alignas(16) unsigned char g1_r5_storage[48][0x600];
static unsigned g1_r5_count;
static uint64_t g1_r5_node(uint64_t parent,const char *name,uint64_t type,float x,float y,float w,float h){
    unsigned i=g1_r5_count++;assert(i<48);uint64_t n=(uintptr_t)g1_r5_storage[i];
    memset((void*)(uintptr_t)n,0,0x600);wr64(n,GVA(type));wr64(n+0x1d8,(uintptr_t)name);wr32(n+0x1e4,112200+i);
    wrss(n+0xc0,x);wrss(n+0xc4,y);wrss(n+0xf0,1);wrss(n+0xf4,1);
    for(unsigned k=0;k<4;++k)wrss(n+0x120+4*k,1);
    wrss(n+0x100,w);wrss(n+0x104,h);wrss(n+0x210,w);wrss(n+0x214,h);
    if(type==0x141DED7D8){wrss(n+0x37c,w);wrss(n+0x3a0,12);wrss(n+0x4d0,w*.75f);wrss(n+0x4d4,h);}
    if(parent){uint64_t last=rd64(parent+0x228);wr64(n+0x230,parent);wr64(n+0x238,last);
        if(last)wr64(last+0x240,n);else wr64(parent+0x220,n);wr64(parent+0x228,n);}
    return n;
}
static unsigned g1_r5_paint_order(uint64_t root,uint64_t wanted,unsigned *order,unsigned depth){
    assert(depth<32);unsigned here=++*order;if(root==wanted)return here;
    unsigned guard=0;uint64_t prev=0;
    for(uint64_t c=rd64(root+0x220);c&&guard++<64;c=rd64(c+0x240)){
        assert(rd64(c+0x230)==root&&rd64(c+0x238)==prev);prev=c;
        unsigned found=g1_r5_paint_order(c,wanted,order,depth+1);if(found)return found;
    }
    assert(prev==rd64(root+0x228));return 0;
}
static void check_g1_round5(const CPU *caller){
    unsigned original_scale=scale,insertions=g1_photo_reparents;CPU cpu=*caller;g1_r5_count=0;fixture_ui_fix("");scale=200;
    const uint64_t element=0x141D78A60,picture=0x141DA2AA8,text=0x141DED7D8;
    uint64_t screen=g1_r5_node(0,"",0x141D7B0B0,0,0,1280,720);
    uint64_t photo=g1_r5_node(screen,"EXT_PHOTO_MODE_PANEL",element,0,0,1280,720);
    uint64_t anim=g1_r5_node(photo,"ANIM",element,0,0,1280,720);
    uint64_t settings=g1_r5_node(anim,"SETTINGS_PANEL",element,0,0,1280,720);
    uint64_t detailed=g1_r5_node(settings,"SETTINGS_DETAILED",element,0,0,1280,720);
    uint64_t left=g1_r5_node(detailed,"settings_left_top_container",element,0,0,400,300);
    g1_r5_node(left,"darken_lefttop",picture,0,0,664,664);
    uint64_t caption=g1_r5_node(left,"CAPTION_LABEL",text,20,250,100,12);
    uint64_t reset=g1_r5_node(detailed,"RESET_SETTINGS_BUTTON",0x141D79F78,0,0,108,24);
    uint64_t reset_ink=g1_r5_node(reset,"TEXT",text,0,0,108,12);
    uint64_t right=g1_r5_node(detailed,"right_bottom_panel",element,-617,-25,64,64);
    uint64_t help=g1_r5_node(right,"HELP_PANEL",element,962.6f,69,282.4f,200);
    uint64_t footer=g1_r5_node(help,"darken_rightbottom",picture,378.4f,316,664,664);
    uint64_t help_mask=g1_r5_node(help,"mask",picture,0,0,64,64);
    wrss(footer+0xe8,180);wrss(footer+0x12c,.2f);wrss(footer+0x2a0,1);
    uint64_t controller_reference=footer;uint32_t footer_id=rd32(footer+0x1e4);
    uint64_t tech=g1_r5_node(screen,"EXT_TECHNOLOGY_PANEL",element,0,0,1280,720);
    uint64_t ta=g1_r5_node(tech,"ANI",element,0,0,1280,720);
    uint64_t tp=g1_r5_node(ta,"TECHTREE_PARENT",element,0,0,1280,720);
    uint64_t detail=g1_r5_node(tp,"DETAILS_WINDOW",element,364.914f,44,317,315);
    uint64_t main=g1_r5_node(detail,"MAIN_LAYOUT",0x141DE0A48,0,0,317,520);
    uint64_t ip=g1_r5_node(main,"INFO_PANE_LAYOUT",0x141DE0A48,0,0,317,303);
    uint64_t costs=g1_r5_node(ip,"COSTS_LAYOUT",0x141DE0A48,0,76,289,59);
    uint64_t time=g1_r5_node(costs,"COST_TIME",text,-106.197f,20.85f,269,12);wrss(time+0x4d0,164.213f);
    uint64_t output=g1_r5_node(ip,"OUTPUT_LAYOUT",0x141DE0A48,0,140,288,111);
    uint64_t building=g1_r5_node(output,"BUILDING_ENTRY",0x141DE0A48,20,5,248,101);
    uint64_t entry=g1_r5_node(building,"ENTRY_LAYOUT",0x141DE0A48,46,-4,202,105);
    uint64_t heading=g1_r5_node(entry,"NAME_TEXT",text,-120,0,202,12);wrss(heading+0x4d0,47.418f);
    cpu.rcx=screen;
    for(unsigned pass=0;pass<3;++pass){
        test_milliseconds+=100;fp_mobile_ui_before(&cpu);
        assert(rd64(detailed+0x220)==footer&&rd64(footer+0x230)==detailed&&rd64(footer+0x240)==left);
        assert(rd64(help+0x220)==help_mask&&rd64(help_mask+0x238)==0);
        unsigned order=0,back=g1_r5_paint_order(detailed,footer,&order,0);order=0;
        unsigned cap=g1_r5_paint_order(detailed,caption,&order,0);order=0;
        unsigned ink=g1_r5_paint_order(detailed,reset_ink,&order,0);assert(back<cap&&back<ink);
        for(unsigned k=0;k<4;++k)assert(rdss(caption+0x120+4*k)==1&&rdss(reset_ink+0x120+4*k)==1);
        assert(controller_reference==footer&&rd32(footer+0x1e4)==footer_id);
        float card[4],r[4],cost_row[4];g1_r2_rect(detail,card);g1_r2_rect(costs,cost_row);
        g1_r2_rect(time,r);assert(r[0]>=card[0]+15.9f*.787f&&r[0]+r[2]<=card[0]+card[2]-15.9f*.787f);
        assert(fabsf(r[0]-cost_row[0]-16*.7873016f)<.01f&&fabsf(r[1]-cost_row[1]-28*.7873016f)<.01f);
        g1_r2_rect(heading,r);assert(r[0]>=card[0]+15.9f*.787f&&r[0]+r[2]<=card[0]+card[2]-15.9f*.787f);
        /* Native alignment/animation can enqueue stale offsets after layout. */
        uint64_t labels[]={time,heading};
        for(unsigned k=0;k<2;++k){float position[4]={-180,20.85f,7,1};CPU queued=cpu;
            queued.rcx=labels[k];queued.rdx=(uintptr_t)position;fp_mobile_ui_position(&queued,position_original);
            g1_r2_rect(labels[k],r);assert(r[0]>=card[0]+15.9f*.787f&&r[0]+r[2]<=card[0]+card[2]-15.9f*.787f);
            assert(rdss(labels[k]+0xc8)==7);
        }
    }
    assert(g1_photo_reparents==insertions+1);
    fixture_ui_fix("1000100");fp_mobile_ui_before(&cpu);
    assert(rd64(footer+0x230)==help&&rd64(help+0x220)==footer&&rd64(footer+0x240)==help_mask);
    assert(rd64(help_mask+0x238)==footer&&rd64(detailed+0x220)==left&&rdss(footer+0x12c)==.2f);
    assert(fabsf(rdss(time+0xc0)+106.197f)<.01f&&rdss(heading+0xc0)==-120);
    fixture_ui_fix("");fp_mobile_ui_before(&cpu);assert(rd64(detailed+0x220)==footer);
    scale=100;fp_mobile_ui_before(&cpu);assert(rd64(help+0x220)==footer&&rd64(detailed+0x220)==left);
    assert(rd64(reset+0x230)==detailed&&rd64(caption+0x230)==left);
    scale=original_scale;fp_mobile_ui_scale();
    puts("{\"g1_round5\":true,\"footer_before_ink\":true,\"native_parent_restore\":true,\"detail_slots\":true,\"late_text_position\":true}");
}
