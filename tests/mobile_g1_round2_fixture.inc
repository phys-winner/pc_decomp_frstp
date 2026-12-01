/* V2 regressions: actual geometry differs from requested geometry; native UIText ink is
 * left aligned; scrollbar hidden bits and nine-slice children need explicit handling. */
static void g1_r2_rect(uint64_t node,float out[4]){
    float x[4]={0,rdss(node+0x100),0,rdss(node+0x100)},y[4]={0,0,rdss(node+0x104),rdss(node+0x104)};
    unsigned depth=0;
    for(uint64_t n=node;n&&depth++<40;n=rd64(n+0x230)){
        float angle=rdss(n+0xe8)*(3.141592654f/180),c=cosf(angle),s=sinf(angle);
        for(unsigned k=0;k<4;++k){float px=(x[k]+rdss(n+0xd0))*rdss(n+0xf0),py=(y[k]+rdss(n+0xd4))*rdss(n+0xf4);
            x[k]=rdss(n+0xc0)+c*px-s*py;y[k]=rdss(n+0xc4)+s*px+c*py;
        }
    }
    out[0]=out[1]=INFINITY;float right=-INFINITY,bottom=-INFINITY;
    for(unsigned k=0;k<4;++k){out[0]=fminf(out[0],x[k]);out[1]=fminf(out[1],y[k]);right=fmaxf(right,x[k]);bottom=fmaxf(bottom,y[k]);}
    out[2]=right-out[0];out[3]=bottom-out[1];
}
static void check_g1_round2(const CPU *caller){
    unsigned original_scale=scale;
    static _Alignas(16) unsigned char storage[51][0x600];
    enum { S,T,A,TOP,TITLE,CLOSE,TP,TREE,CANVAS,TABS,TAB,CLIP,SHOW,MOVE,CAPTION,HB,VB,
        SOCIAL,FRAME,CARD,ANIM,BG,HUE,LEFT,CENTER,RIGHT,TEXT_CLIP,TEXT_ANIM,NAME,COMMENT,MASK,PORTRAIT,
        PHOTO,PHOTO_ANIM,SETTINGS,DETAILED,LEFT_TOP,DARK_LEFT,DARK_RIGHT,LAW,LAW_ANIM,LAW_BG,LAW_BLUR,LAW_VIEW,LAW_CLIP,LAW_TREE,LAW_PANEL,LAW_LEFT,LAW_RIGHT,LAW_LEFT_NAME,LAW_RIGHT_NAME };
    const char *names[]={"","EXT_TECHNOLOGY_PANEL","ANI","top","TITLE","CLOSE_BUTTON","TECHTREE_PARENT","TECHTREE","CANVAS_CONTENT_PANEL",
        "TABS_LAYOUT","TAB_BUTTON","clip","show_anim","move_anim","NAME_TEXT","HORIZONTAL_SCROLL_BAR","VERTICAL_SCROLL_BAR",
        "EXT_SOCIAL_COMMENTS_PANEL","FRAME","COMMENT_PANEL","","bg","bg_hue","left_side","center","right_side","text_clip","text_anim","TEXT_NAME","TEXT_COMMENT","portrait_mask","PORTRAIT",
        "EXT_PHOTO_MODE_PANEL","ANIM","SETTINGS_PANEL","SETTINGS_DETAILED","settings_left_top_container","darken_lefttop","darken_rightbottom",
        "EXT_SOCIOTECH_PANEL","ANIM","background","bg blur","TREE_VIEW","TreeClip","SOCIOTECHTREE","TREE_PANEL","LEFT_OR_ENTRY","RIGHT_OR_ENTRY","TECH_NAME","TECH_NAME"};
    const unsigned parent[]={0,S,T,A,TOP,TOP,A,TP,TREE,TP,TABS,TAB,CLIP,SHOW,MOVE,TP,TP,
        S,SOCIAL,FRAME,CARD,ANIM,BG,HUE,HUE,HUE,ANIM,TEXT_CLIP,TEXT_ANIM,TEXT_ANIM,ANIM,MASK,
        S,PHOTO,PHOTO_ANIM,SETTINGS,DETAILED,LEFT_TOP,DETAILED,
        S,LAW,LAW_ANIM,LAW_BG,LAW_ANIM,LAW_VIEW,LAW_CLIP,LAW_TREE,LAW_PANEL,LAW_PANEL,LAW_LEFT,LAW_RIGHT};
    uint64_t n[51];memset(storage,0,sizeof(storage));
    for(unsigned i=0;i<51;++i){
        n[i]=(uintptr_t)storage[i];wr64(n[i],GVA(i==S?0x141D7B0B0:i==TREE?0x141DA74C8:
            i==TITLE||i==CAPTION||i==NAME||i==COMMENT||i==LAW_LEFT_NAME||i==LAW_RIGHT_NAME?0x141DED7D8:i==HB||i==VB?0x141EDB0F8:
            i==LAW_BLUR||i==TEXT_CLIP||i==MASK||i==PORTRAIT||i==LEFT||i==CENTER||i==RIGHT||i==DARK_LEFT||i==DARK_RIGHT?0x141DA2AA8:0x141D78A60));
        wr64(n[i]+0x1d8,(uintptr_t)names[i]);wr32(n[i]+0x1e4,48200+i);
        wrss(n[i]+0xf0,1);wrss(n[i]+0xf4,1);wrss(n[i]+0x100,100);wrss(n[i]+0x104,60);wrss(n[i]+0x210,100);wrss(n[i]+0x214,60);
        if(i){wr64(n[i]+0x230,n[parent[i]]);wr64(n[i]+0x240,rd64(n[parent[i]]+0x220));wr64(n[parent[i]]+0x220,n[i]);}
    }
    wrss(n[CLOSE]+0x100,164);wrss(n[CLOSE]+0x210,164);wrss(n[CLOSE]+0x104,37);wrss(n[CLOSE]+0x214,37);
    unsigned texts[]={TITLE,CAPTION,NAME,COMMENT};
    for(unsigned j=0;j<4;++j){uint64_t t=n[texts[j]];wrss(t+0x3a0,j?12:30);wrss(t+0x37c,100);wrss(t+0x4d0,j?60:164.189f);wrss(t+0x4d4,j==3?80:40);}
    wrss(n[TREE]+0xf0,.55f);wrss(n[TREE]+0xf4,.55f);wr32(n[TREE]+0x370,3);
    wrss(n[HB]+0xf0,0);wrss(n[HB]+0xf4,0);wrss(n[VB]+0xf0,0);wrss(n[VB]+0xf4,0);
    wr32(n[HB]+0x1e0,2);wr32(n[VB]+0x1e0,2);
    wrss(n[DARK_RIGHT]+0xe8,180); /* Native PhotoModePanel, omitted by TSV dumps. */
    wrss(n[BG]+0x100,365.026f);wrss(n[BG]+0x104,54.363f);
    wrss(n[ANIM]+0xc0,45);wrss(n[ANIM]+0xc4,24);
    wrss(n[LAW_BLUR]+0x100,1700);wrss(n[LAW_BLUR]+0x210,1700);wrss(n[LAW_BLUR]+0x104,1200);wrss(n[LAW_BLUR]+0x214,1200);
    wrss(n[LAW_LEFT]+0xc0,100);wrss(n[LAW_LEFT]+0xd0,-100);wrss(n[LAW_RIGHT]+0xc0,60);
    for(unsigned i=LAW_LEFT_NAME;i<=LAW_RIGHT_NAME;++i){
        wrss(n[i]+0xc0,i==LAW_LEFT_NAME?21.55f:77.55f);wrss(n[i]+0xc4,86);wrss(n[i]+0xd0,-150);wrss(n[i]+0xd4,-43);
        wrss(n[i]+0xf0,.5f);wrss(n[i]+0xf4,.5f);wrss(n[i]+0x3a0,27);wrss(n[i]+0x37c,300);
        wrss(n[i]+0x100,300);wrss(n[i]+0x210,300);wrss(n[i]+0x104,86);wrss(n[i]+0x214,86);wrss(n[i]+0x4d0,120);wrss(n[i]+0x4d4,80);
    }
    CPU cpu=*caller;cpu.rcx=n[S];fixture_ui_fix("");scale=200;
    g1_deferred_fixture=1;unsigned invalidated=g1_transform_invalidations;
    for(unsigned pass=0;pass<3;++pass){
        test_milliseconds+=100;fp_mobile_ui_before(&cpu);float r[4];
        g1_r2_rect(n[TREE],r);assert(fabsf(r[0]-78)<.01f&&fabsf(r[1]-98)<.01f&&fabsf(r[2]-536)<.01f&&fabsf(r[3]-202)<.01f);
        assert(fabsf(rdss(n[TREE]+0xf0)-.72f)<.0001f);
        g1_r2_rect(n[TITLE],r);assert(fabsf(r[0]+rdss(n[TITLE]+0x4d0)*rdss(n[TITLE]+0xf0)*.5f-315.6f)<.01f);
        g1_r2_rect(n[CAPTION],r);assert(fabsf(r[0]+rdss(n[CAPTION]+0x4d0)*rdss(n[CAPTION]+0xf0)*.5f-87)<.01f);
        g1_r2_rect(n[HB],r);assert(fabsf(r[1]-302)<.01f&&fabsf(r[2]-550)<.01f&&r[3]>16&&!(rd32(n[HB]+0x1e0)&2));
        assert(!(rd32(n[VB]+0x1e0)&2)&&rdss(n[VB]+0xf0)>.69f);
        float card[4],back[4],text[4],mask[4],portrait[4];
        g1_r2_rect(n[CARD],card);g1_r2_rect(n[BG],back);g1_r2_rect(n[COMMENT],text);g1_r2_rect(n[TEXT_CLIP],mask);g1_r2_rect(n[PORTRAIT],portrait);
        assert(fabsf(card[0]-268)<.01f&&fabsf(card[1]-210)<.01f&&fabsf(back[2]-360)<.01f&&fabsf(back[3]-92)<.01f);
        assert(text[0]>=mask[0]+15.9f&&text[0]+text[2]<=mask[0]+mask[2]-11.9f);
        assert(text[1]+text[3]<=card[1]+card[3]-5&&portrait[0]+portrait[2]<text[0]);
        g1_r2_rect(n[CENTER],r);assert(fabsf(r[0]-304)<.01f&&fabsf(r[2]-288)<.01f&&fabsf(r[3]-92)<.01f);
        float split_left[4],split_right[4],entry[4];
        g1_r2_rect(n[LAW_LEFT_NAME],split_left);g1_r2_rect(n[LAW_RIGHT_NAME],split_right);g1_r2_rect(n[LAW_LEFT],entry);
        float left_ink=rdss(n[LAW_LEFT_NAME]+0x4d0)*rdss(n[LAW_LEFT_NAME]+0xf0),right_ink=rdss(n[LAW_RIGHT_NAME]+0x4d0)*rdss(n[LAW_RIGHT_NAME]+0xf0);
        assert(left_ink<=54.01f&&right_ink<=54.01f&&split_left[0]+left_ink+5.9f<=split_right[0]);
        assert(fabsf(split_left[0]+left_ink*.5f-entry[0]-100.7f)<.01f);
        assert(rdss(n[LAW_BLUR]+0xf0)>.69f);
        g1_r2_rect(n[DARK_LEFT],r);assert(r[0]<=50&&r[1]<=44&&r[0]+r[2]>=220&&r[1]+r[3]>=352);
        g1_r2_rect(n[DARK_RIGHT],r);assert(r[0]<=0&&r[1]<=253&&r[0]+r[2]>=640&&r[1]+r[3]>=360);
    }
    assert(g1_transform_invalidations>invalidated);g1_deferred_fixture=0;
    fixture_ui_fix("1000000");fp_mobile_ui_before(&cpu);
    assert((rd32(n[HB]+0x1e0)&2)&&(rd32(n[VB]+0x1e0)&2)&&rdss(n[HB]+0xf0)==0);
    fixture_ui_fix("");fp_mobile_ui_before(&cpu);assert(!(rd32(n[HB]+0x1e0)&2));
    scale=100;fp_mobile_ui_before(&cpu);
    assert((rd32(n[HB]+0x1e0)&2)&&(rd32(n[VB]+0x1e0)&2)&&rdss(n[HB]+0xf0)==0);
    scale=original_scale;fp_mobile_ui_scale();
    printf("{\"g1_round2\":true,\"deferred_actual_geometry\":true,\"ink_centres\":true,\"comment_clip_padding\":true,\"bar_restore\":true}\n");
}
