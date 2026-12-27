/* First page of the law book: the red "wait ... before a new law" stands right above the caption at every scale of the
 * interface; its own place (y 614 of 720) is below the smaller canvas.  At 100 % nothing is moved. */
static void check_law_cooldown(const CPU *caller,uint64_t screen,uint64_t frame){
    CPU cpu=*caller;cpu.rcx=screen;
    uint64_t root=law_selected_node(0x5110,"EXT_SOCIOTECH_PANEL",frame,640,360,1280,720,1);wrss(root+0xd0,-640);wrss(root+0xd4,-360);
    uint64_t anim=law_selected_node(0x5111,"ANIM",root,0,0,1280,720,1),view=law_selected_node(0x5112,"CATEGORIES_VIEW",anim,0,0,1280,720,1);
    uint64_t content=law_selected_node(0x5113,"CONTENT",view,-2,0,1280,600,1),text=law_selected_node(0x5114,"COOLDOWN_ACTIVE_TEXT",content,642.5f,614,275,24,1);
    wrss(text+0xd0,-137.5f);wrss(text+0xd4,-12);
    law_selected_node(0x5116,"CATEGORIES_LAYOUT",content,63,-1,1163.95f,487,1);
    uint64_t header=law_selected_node(0x5115,"HEADER",view,0,656,1280,100,1);
    float bounds[4],authored[4];law_selected_bounds(text,authored);
    static const unsigned scales[]={100,200,100,150,100,110,100};
    for(unsigned i=0;i<sizeof(scales)/sizeof(scales[0]);++i){
        scale=scales[i];law_selected_frame(&cpu);law_selected_frame(&cpu);law_selected_bounds(text,bounds);
        if(scale==100){
            assert(!memcmp(bounds,authored,sizeof(bounds))&&rdss(text+0xc0)==642.5f&&rdss(text+0xc4)==614&&rdss(text+0xf0)==1);continue;
        }
        float width=rdss(GVA(0x142980e60)),height=rdss(GVA(0x142980e64)),caption_top=rdss(header+0xc4)-34*rdss(header+0xf4);
        assert(fabsf(bounds[0]+bounds[2]*.5f-width*.5f)<.01f&&bounds[1]>height*.6f&&bounds[1]+bounds[3]<height);
        assert(fabsf(bounds[1]+bounds[3]-caption_top)<.01f&&bounds[3]>=18&&bounds[2]/width>=275/1280.f);
    }
    puts("{\"success\":true,\"law_cooldown\":true}");
}
