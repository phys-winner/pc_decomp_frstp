static void check_mobile_selection_rows(CPU *cpu){
    unsigned relayout_before=layout_relayout_calls;
    /* V2 Q16: a 33-unit header leaves only 121 body units in the 154-unit table.
     * Use native row records so enlargement and a later taller row are both covered. */
    static _Alignas(16) unsigned char storage[11][0x600],row_data[6][96],cell_data[6][80];
    static uint64_t row_list[6],cell_list[6],pane_ref,bar_ref;
    uint64_t n[11];const char *names[]={"","EXT_SELECTION_PANEL","EXT_TAB_CITIZEN_LIST",
        "EXT_MULTIPLE_SELECTION_CITIZEN_DETAILS","TABLE","BUTTONS","SCROLL_BAR","","background","","BAR"};
    unsigned parents[]={0,0,1,2,3,3,3,4,7,7,6};
    for(unsigned i=0;i<11;++i){
        n[i]=(uintptr_t)storage[i];
        wr64(n[i],GVA(i==2?0x141EDFC48:i==3?0x141EE7740:i==4?0x141DE15E0:i==6?0x141EDB0F8:i==9?0x141DA74C8:0x141D78A60));
        wr64(n[i]+0x1d8,(uintptr_t)names[i]);wr32(n[i]+0x1e4,78000+i);
        wrss(n[i]+0xf0,i==6?.9f:1);wrss(n[i]+0xf4,i==6?.9f:1);
        float w=i==1?342:i==4||i==7||i==8||i==9?311:330;
        float h=i==1?596:i==2||i==3?184:i==4||i==7?154:i==5?30:i==8?33:i==9?121:23;
        wrss(n[i]+0x100,w);wrss(n[i]+0x210,w);wrss(n[i]+0x104,h);wrss(n[i]+0x214,h);
        if(i){uint64_t parent=n[parents[i]],child=rd64(parent+0x220);wr64(n[i]+0x230,parent);
            if(!child)wr64(parent+0x220,n[i]);else{while(rd64(child+0x240))child=rd64(child+0x240);wr64(child+0x240,n[i]);}}
    }
    wrss(n[2]+0xc4,56);wrss(n[5]+0xc4,154);wrss(n[9]+0xc4,33);
    wrss(n[6]+0x100,191.111111f);wrss(n[6]+0x210,191.111111f);
    pane_ref=n[9];bar_ref=n[10];wr64(n[6]+0x2e0,(uintptr_t)&pane_ref);wr64(n[6]+0x318,(uintptr_t)&bar_ref);
    wr64(n[4]+0x2f0,(uintptr_t)row_list);wr32(n[4]+0x2f8,6);wrss(n[4]+0x460,24);
    for(unsigned i=0;i<6;++i){
        row_list[i]=(uintptr_t)row_data[i];cell_list[i]=(uintptr_t)cell_data[i];
        wr64(row_list[i]+24,n[4]);wrss(row_list[i]+52,24);wrss(row_list[i]+48,24*i);
        wr64(row_list[i]+72,(uintptr_t)&cell_list[i]);wr32(row_list[i]+80,1);wrss(cell_list[i]+52,24);
    }
    uint64_t saved=cpu->rcx;cpu->rcx=n[0];fixture_ui_fix("");scale=200;
    for(unsigned pass=0;pass<3;++pass){
        fp_mobile_ui_before(cpu);
        assert(rdss(n[4]+0x104)==163&&rdss(n[4]+0x214)==163);
        assert(rdss(n[4]+0x104)-rdss(n[8]+0x104)==5*rdss(row_list[0]+52));
        assert(rdss(row_list[4]+48)+rdss(row_list[4]+52)==130);
        assert(rdss(n[5]+0xc4)==163&&rdss(n[1]+0x104)==268);
        assert(fabsf(rdss(n[6]+0x100)-(163/.9f+20))<.001f);
    }
    /* If a row becomes taller, keep the largest complete prefix that fits the frame. */
    wrss(row_list[0]+52,40);wrss(cell_list[0]+52,40);fp_mobile_ui_before(cpu);
    assert(rdss(n[4]+0x104)==151&&rdss(n[5]+0xc4)==151);
    assert(rdss(n[4]+0x104)-33==40+3*26);
    assert(56+rdss(n[5]+0xc4)+rdss(n[5]+0x104)<=268-8);
    assert(rd64(n[4]+0x2f0)==(uintptr_t)row_list&&rd32(n[4]+0x2f8)==6);
    wrss(row_list[0]+52,26);wrss(cell_list[0]+52,24);
    fixture_ui_fix("8000");fp_mobile_ui_before(cpu);
    assert(rdss(n[4]+0x104)==154&&rdss(n[5]+0xc4)==154);
    assert(fabsf(rdss(n[6]+0x100)-(154/.9f+20))<.001f);
    fixture_ui_fix("");fp_mobile_ui_before(cpu);assert(rdss(n[4]+0x104)==163&&rdss(n[5]+0xc4)==163);
    scale=150;fp_mobile_ui_before(cpu);assert(rdss(n[4]+0x104)==163&&rdss(n[5]+0xc4)==163);
    scale=100;fp_mobile_ui_before(cpu);
    assert(rdss(n[4]+0x104)==154&&rdss(n[5]+0xc4)==154&&rdss(n[4]+0x460)==24);
    assert(rdss(n[1]+0x104)==596&&rdss(row_list[0]+52)==24);
    assert(fabsf(rdss(n[6]+0x100)-191.111111f)<.001f);
    cpu->rcx=saved;layout_relayout_calls=relayout_before;
}
