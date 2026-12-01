/* V4 regressions: unnamed law pane, actual tier slices, opaque photo footer,
 * and a research COUNT displaced into building prose. Use the V4 hierarchy. */
static _Alignas(16) unsigned char g1_r4_storage[48][0x600];
static unsigned g1_r4_count;
static uint64_t g1_r4_node(uint64_t parent,const char *name,uint64_t type,float x,float y,float w,float h){
    unsigned i=g1_r4_count++;assert(i<48);uint64_t n=(uintptr_t)g1_r4_storage[i];
    memset((void*)(uintptr_t)n,0,0x600);wr64(n,GVA(type));wr64(n+0x1d8,(uintptr_t)name);wr32(n+0x1e4,110200+i);
    wrss(n+0xc0,x);wrss(n+0xc4,y);wrss(n+0xf0,1);wrss(n+0xf4,1);
    wrss(n+0x100,w);wrss(n+0x104,h);wrss(n+0x210,w);wrss(n+0x214,h);
    if(type==0x141DED7D8){wrss(n+0x37c,w);wrss(n+0x3a0,12);}
    if(parent){wr64(n+0x230,parent);wr64(n+0x240,rd64(parent+0x220));wr64(parent+0x220,n);}
    return n;
}
static void check_g1_round4(const CPU *caller){
    unsigned original_scale=scale;CPU cpu=*caller;g1_r4_count=0;fixture_ui_fix("");scale=200;
    const uint64_t element=0x141D78A60,picture=0x141DA2AA8,text=0x141DED7D8;
    uint64_t screen=g1_r4_node(0,"",0x141D7B0B0,0,0,1280,720);
    uint64_t law=g1_r4_node(screen,"EXT_SOCIOTECH_PANEL",element,0,0,1280,720);
    uint64_t ani=g1_r4_node(law,"ANIM",element,0,0,1280,720);
    uint64_t tree=g1_r4_node(ani,"TREE_VIEW",element,0,0,1280,720);
    uint64_t content=g1_r4_node(tree,"CONTENT",element,0,0,1280,720);
    uint64_t info=g1_r4_node(content,"INFO_PANEL",element,997,194,320,680);
    uint64_t mask=g1_r4_node(info,"SFX_MASK",0x141D796F8,-12,-13,64,64);
    uint64_t table=g1_r4_node(mask,"Table",element,-55,265,412,363);
    uint64_t decoration=g1_r4_node(table,NULL,picture,320,9,317,294);
    uint64_t line=g1_r4_node(mask,"Line",picture,95,213,220,140);
    uint64_t pane=g1_r4_node(table,NULL,0x141DA74C8,-11,169,322,99);
    uint64_t output=g1_r4_node(pane,"OUTPUT_LAYOUT",0x141DE0A48,6,1,286,114);
    uint64_t effects=g1_r4_node(output,"EFFECTS_LAYOUT",0x141DE0A48,0,0,286,114);
    uint64_t last=g1_r4_node(effects,"TEXT",text,16,95,250,19);
    uint64_t photo=g1_r4_node(screen,"EXT_PHOTO_MODE_PANEL",element,0,0,1280,720);
    uint64_t pa=g1_r4_node(photo,"ANIM",element,0,0,1280,720);
    uint64_t settings=g1_r4_node(pa,"SETTINGS_PANEL",element,0,0,1280,720);
    uint64_t detailed=g1_r4_node(settings,"SETTINGS_DETAILED",element,0,0,1280,720);
    uint64_t footer=g1_r4_node(detailed,"darken_rightbottom",picture,640,360,664,664);
    wrss(footer+0xe8,180);wrss(footer+0x12c,.2f);wrss(footer+0x2a0,1);wrss(footer+0x2c0,0);wrss(footer+0x340,.25f);
    uint64_t tech=g1_r4_node(screen,"EXT_TECHNOLOGY_PANEL",element,0,0,1280,720);
    uint64_t ta=g1_r4_node(tech,"ANI",element,0,0,1280,720);
    uint64_t tp=g1_r4_node(ta,"TECHTREE_PARENT",element,0,0,1280,720);
    uint64_t ts=g1_r4_node(tp,"TECHTREE",0x141DA74C8,0,0,1110,616);
    uint64_t canvas=g1_r4_node(ts,"CANVAS_CONTENT_PANEL",element,0,0,1110,616);
    uint64_t tier=g1_r4_node(canvas,"TIER_PANEL",element,0,96,1110,77);wrss(tier+0xf4,1.35f);
    uint64_t middle=g1_r4_node(tier,"middle",element,-23,2,565,65);wrss(middle+0xf0,2);
    uint64_t stroke=g1_r4_node(middle,"Table_stroke",picture,23,-1,538,67);
    uint64_t bg=g1_r4_node(middle,"Table_BG",picture,23,-1,538,66.75f);
    uint64_t detail=g1_r4_node(tp,"DETAILS_WINDOW",element,0,0,317,315);
    uint64_t main=g1_r4_node(detail,"MAIN_LAYOUT",0x141DE0A48,0,0,317,520);
    uint64_t ip=g1_r4_node(main,"INFO_PANE_LAYOUT",0x141DE0A48,0,0,317,303);
    uint64_t op=g1_r4_node(ip,"OUTPUT_LAYOUT",0x141DE0A48,0,140,288,111);
    uint64_t building=g1_r4_node(op,"BUILDING_ENTRY",0x141DE0A48,20,5,248,101);
    uint64_t entry=g1_r4_node(building,"ENTRY_LAYOUT",0x141DE0A48,46,-4,202,105);
    uint64_t name=g1_r4_node(entry,"NAME_TEXT",text,0,0,202,12);
    uint64_t prose=g1_r4_node(entry,"DESCRIPTION_TEXT",text,0,16,175,40);
    uint64_t cost=g1_r4_node(entry,"BUILDING_COST_LAYOUT",0x141DE0A48,0,76,156,28);
    uint64_t item=g1_r4_node(cost,"ITEM",element,0,3,40,18);
    uint64_t count=g1_r4_node(item,"COUNT",text,20,0,34,10);
    uint64_t research=g1_r4_node(ip,"COSTS_LAYOUT",0x141DE0A48,0,76,289,59);
    uint64_t resources=g1_r4_node(research,"RESOURCES_COST_LAYOUT",0x141DE0A48,10,0,269,23);
    uint64_t research_item=g1_r4_node(resources,"ITEM",element,107.5f,0,54,23);
    uint64_t research_count=g1_r4_node(research_item,"COUNT",text,20,108.5f,34,18);
    wrss(research_count+0x3a0,18);wrss(research_count+0x4d0,10);
    wrss(name+0x3a0,12);wrss(name+0x4d0,48);wrss(prose+0x3a0,12);wrss(prose+0x4d0,192);wrss(prose+0x4d4,96);
    wrss(count+0x3a0,10);wrss(count+0x4d0,9);
    cpu.rcx=screen;
    for(unsigned pass=0;pass<3;++pass){
        wrss(footer+0x12c,.2f);test_milliseconds+=100;fp_mobile_ui_before(&cpu);
        float p[4],o[4],e[4],f[4],border[4],caption[4],resource[4];
        g1_r2_rect(pane,p);g1_r2_rect(output,o);g1_r2_rect(last,e);g1_r2_rect(footer,f);
        assert(fabsf(p[0]-148.8f)<.01f&&fabsf(p[1]-264)<.01f&&fabsf(p[3]-88)<.01f);
        assert(o[1]>=p[1]+1.9f&&e[1]+e[3]<=p[1]+p[3]-1.9f);
        assert((rd32(decoration+0x1e0)&1)&&(rd32(line+0x1e0)&1));
        assert(f[0]<=0&&f[1]<=253&&f[0]+f[2]>=640&&f[1]+f[3]>=360);
        assert(fabsf(rdss(footer+0x12c)-.94f)<.001f&&rdss(footer+0x2a0)==.001f&&rdss(footer+0x2c0)==.001f&&rdss(footer+0x340)==0);
        g1_r2_rect(stroke,border);g1_r2_rect(tier,caption);
        assert(fabsf(border[1]+border[3]-caption[1]-caption[3])<.01f&&fabsf(border[3]-87*.72f)<.01f);
        assert(fabsf(rdss(bg+0x104)-87)<.01f);
        g1_r2_rect(prose,caption);g1_r2_rect(count,resource);
        assert(caption[1]+caption[3]+12*.787f<=resource[1]);
        assert(rdss(prose+0x4d4)*rdss(prose+0xf4)<=48.01f);
        g1_r2_rect(research_item,p);g1_r2_rect(research_count,o);
        assert(o[0]>=p[0]+19.9f*.787f&&o[1]>=p[1]&&o[1]+o[3]<=p[1]+p[3]);
        assert(o[1]+o[3]+20*.787f<caption[1]);
    }
    fixture_ui_fix("1004100");fp_mobile_ui_before(&cpu);
    assert(!(rd32(decoration+0x1e0)&1)&&!(rd32(line+0x1e0)&1));
    assert(rdss(footer+0x12c)==.2f&&rdss(footer+0x2a0)==1&&rdss(footer+0x340)==.25f);
    assert(rdss(pane+0x100)==322&&rdss(pane+0x104)==99&&rdss(stroke+0x104)==67&&rdss(cost+0xc4)==76);
    assert(rdss(research_count+0xc4)==108.5f);
    fixture_ui_fix("");fp_mobile_ui_before(&cpu);scale=100;fp_mobile_ui_before(&cpu);
    assert(rdss(footer+0x12c)==.2f&&rdss(footer+0x2a0)==1&&!(rd32(decoration+0x1e0)&1)&&rdss(stroke+0x104)==67);
    scale=original_scale;fp_mobile_ui_scale();
    puts("{\"g1_round4\":true,\"anonymous_pane\":true,\"opaque_footer_restore\":true,\"painted_tier_slices\":true,\"cost_prose_gap\":true}");
}
