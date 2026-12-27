/* V3: recreate enough native modal nodes to cross both former fixed registries. */
static void check_g1_round3(const CPU *caller){
    unsigned original_scale=scale;CPU cpu=*caller;
    static _Alignas(16) unsigned char law[10][0x600],early[10][0x600];uint64_t n[10];
    uint64_t early_root=(uintptr_t)early[0],handle=(uintptr_t)&early_root;
    uint64_t old_screens=rd64(GVA(0x1429822D0));unsigned old_screen_count=rd32(GVA(0x1429822D0)+8);
    const char *names[]={"","EXT_SOCIOTECH_PANEL","ANIM","TREE_VIEW","CONTENT","INFO_PANEL","SFX_MASK","Table","ACTIVATE_SOCIOTECH_BUTTON","CUSTOM_CLOSE_BUTTON"};
    const unsigned parent[]={0,0,1,2,3,4,5,6,6,2};
    fixture_ui_fix("");scale=200;
    for(unsigned generation=0;generation<2300;++generation){
        unsigned char (*storage)[0x600]=generation?law:early;
        for(unsigned i=0;i<10;++i)guest_destroy((uintptr_t)storage[i],0x600);
        memset(storage,0,sizeof(law));
        for(unsigned i=0;i<10;++i){
            n[i]=(uintptr_t)storage[i];wr64(n[i],GVA(i==0?0x141D7B0B0:i==6?0x141D796F8:i==8||i==9?0x141D79F78:0x141D78A60));
            wr64(n[i]+0x1d8,(uintptr_t)names[i]);wr32(n[i]+0x1e4,60200+generation*16+i);
            wrss(n[i]+0xf0,1);wrss(n[i]+0xf4,1);wrss(n[i]+0x100,1280);wrss(n[i]+0x104,720);wrss(n[i]+0x210,1280);wrss(n[i]+0x214,720);
            if(i){wr64(n[i]+0x230,n[parent[i]]);wr64(n[i]+0x240,rd64(n[parent[i]]+0x220));wr64(n[parent[i]]+0x220,n[i]);}
        }
        wrss(n[1]+0xc0,640);wrss(n[1]+0xc4,360);wrss(n[1]+0xd0,-640);wrss(n[1]+0xd4,-360);
        wrss(n[5]+0xc0,997);wrss(n[5]+0xc4,194);wrss(n[5]+0xf0,.9f);wrss(n[5]+0xf4,.9f);
        wrss(n[6]+0xc0,-12);wrss(n[6]+0xc4,-13);
        wrss(n[7]+0xc0,-55);wrss(n[7]+0xc4,265);wrss(n[7]+0x100,412);wrss(n[7]+0x104,363);wrss(n[7]+0x210,412);wrss(n[7]+0x214,363);
        wrss(n[8]+0xc0,96);wrss(n[8]+0xc4,358);wrss(n[8]+0xd0,-110);wrss(n[8]+0xd4,-20);
        wrss(n[8]+0x100,220);wrss(n[8]+0x104,40);wrss(n[8]+0x210,220);wrss(n[8]+0x214,40);
        wrss(n[9]+0xc0,1184+generation*.001f);wrss(n[9]+0xc4,60.5f);wrss(n[9]+0xd0,-82);wrss(n[9]+0xd4,-18.5f);wrss(n[9]+0xf0,.8f);wrss(n[9]+0xf4,.8f);
        wrss(n[9]+0x100,164);wrss(n[9]+0x104,37);wrss(n[9]+0x210,164);wrss(n[9]+0x214,37);
        cpu.rcx=n[0];test_milliseconds+=100;fp_mobile_ui_before(&cpu);
        if(!generation){wr64(GVA(0x1429822D0),(uintptr_t)&handle);wr32(GVA(0x1429822D0)+8,1);wr32(early_root+0x1e0,2);}
        check_layout_registry_bound();
        if(generation%257==0||generation==2299){
            float close[4],sign[4],info[4],root[4];g1_r2_rect(n[9],close);g1_r2_rect(n[8],sign);g1_r2_rect(n[5],info);g1_r2_rect(n[1],root);
            assert(fabsf(root[2]-640)<.01f&&fabsf(root[3]-360)<.01f&&fabsf(info[0])<.01f&&fabsf(info[1])<.01f);
            assert(close[0]>=0&&close[0]+close[2]<=640&&close[1]>=0&&close[1]+close[3]<=360);
            assert(fabsf(close[0]-496.8f)<.01f&&fabsf(close[1]-8)<.01f);
            assert(fabsf(sign[0]-172.4f)<.01f&&fabsf(sign[1]-186)<.01f&&sign[0]+sign[2]<640&&sign[1]+sign[3]<360);
        }
    }
    /* The early hidden screen remains live throughout collection and slot reuse. */
    for(unsigned i=0;i<10;++i)n[i]=(uintptr_t)early[i];
    wr32(early_root+0x1e0,0);cpu.rcx=early_root;
    scale=100;fp_mobile_ui_before(&cpu);
    assert(rdss(n[1]+0x100)==1280&&rdss(n[9]+0xc0)==1184&&rdss(n[8]+0xc0)==96&&rdss(n[5]+0xc0)==997);
    wr64(GVA(0x1429822D0),old_screens);wr32(GVA(0x1429822D0)+8,old_screen_count);
    /* Dense 104 x 96 native node pitch and 77 x 1.35 tier height from V3. */
    static _Alignas(16) unsigned char tech[22][0x600];uint64_t t[22];
    const char *tn[]={"","EXT_TECHNOLOGY_PANEL","ANI","TECHTREE_PARENT","TECHTREE","CANVAS_CONTENT_PANEL","TECHTREE_CLIP",
        "TECH_ENTRY","BUTTON","DESCRIPTION","TECH_NAME","TECH_ENTRY","BUTTON","DESCRIPTION","TECH_NAME","TECH_ENTRY","BUTTON","DESCRIPTION","TECH_NAME","TIER_PANEL","TIER_PANEL","CITY_RESOURCES_LAYOUT"};
    const unsigned tp[]={0,0,1,2,3,4,5,6,7,8,9,6,11,12,13,6,15,16,17,5,5,2};
    for(unsigned i=0;i<22;++i){
        t[i]=(uintptr_t)tech[i];memset(tech[i],0,sizeof(tech[i]));wr64(t[i],GVA(i==0?0x141D7B0B0:i==4?0x141DA74C8:i==10||i==14||i==18?0x141DED7D8:0x141D78A60));
        wr64(t[i]+0x1d8,(uintptr_t)tn[i]);wr32(t[i]+0x1e4,100200+i);wrss(t[i]+0xf0,1);wrss(t[i]+0xf4,1);
        wrss(t[i]+0x100,1110);wrss(t[i]+0x104,616);wrss(t[i]+0x210,1110);wrss(t[i]+0x214,616);
        if(i){wr64(t[i]+0x230,t[tp[i]]);wr64(t[i]+0x240,rd64(t[tp[i]]+0x220));wr64(t[tp[i]]+0x220,t[i]);}
    }
    for(unsigned row=0;row<3;++row){unsigned e=7+4*row,b=e+1,d=e+2,x=e+3;
        wrss(t[e]+0xc0,row==1?232:128);wrss(t[e]+0xc4,row==2?232:136);wrss(t[e]+0xd0,-43);wrss(t[e]+0xd4,-43);
        wrss(t[b]+0xc0,28);wrss(t[b]+0xc4,33);wrss(t[d]+0xc0,-36.2f);wrss(t[d]+0xc4,27);wrss(t[d]+0xf0,1.1f);wrss(t[d]+0xf4,1.1f);
        wrss(t[d]+0x100,88);wrss(t[d]+0x104,28);wrss(t[d]+0x210,88);wrss(t[d]+0x214,28);
        wrss(t[x]+0x3a0,23);wrss(t[x]+0x37c,88);wrss(t[x]+0x4d0,180);wrss(t[x]+0x4d4,80);
    }
    for(unsigned i=19;i<=20;++i){wrss(t[i]+0xc4,i==19?96:192);wrss(t[i]+0xf4,1.35f);wrss(t[i]+0x104,77);wrss(t[i]+0x214,77);}
    cpu.rcx=t[0];scale=200;
    for(unsigned pass=0;pass<3;++pass){
        fp_mobile_ui_before(&cpu);float a[4],b[4],tier[4],next[4];g1_r2_rect(t[10],a);g1_r2_rect(t[14],b);g1_r2_rect(t[19],tier);g1_r2_rect(t[20],next);
        float ink_a=rdss(t[10]+0x4d0)*rdss(t[10]+0xf0),ink_b=rdss(t[14]+0x4d0)*rdss(t[14]+0xf0);
        /* DESCRIPTION is now .72 in canvas; glyphs must fit their own width/height. */
        ink_a*=rdss(t[9]+0xf0)*rdss(t[4]+0xf0);ink_b*=rdss(t[13]+0xf0)*rdss(t[4]+0xf0);
        assert(a[0]+ink_a+5<=b[0]&&ink_a<=92*.72f+.01f&&ink_b<=92*.72f+.01f);
        assert(rdss(t[10]+0x4d4)*rdss(t[10]+0xf4)<=26.01f);
        assert(a[1]+a[3]+2<=tier[1]+tier[3]&&tier[1]+tier[3]+5<=next[1]);
    }
    scale=100;fp_mobile_ui_before(&cpu);assert(fabsf(rdss(t[19]+0xf4)-1.35f)<.0001f&&rdss(t[19]+0x104)==77);
    scale=original_scale;fp_mobile_ui_scale();puts("{\"g1_round3\":true,\"recreated_law_screens\":2300,\"close_sign_contained\":true,\"early_page_restore\":true,\"dense_tier_captions\":true}");
}
