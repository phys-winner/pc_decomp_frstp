/* Gen-13 selection recipes. Included after the measured text/layout helpers.
 * ui_fix disable bits use Qn = 1u << (n-1), shared across recipe groups. */
typedef struct {uint64_t node;uint32_t id;float font,desktop;unsigned bit;} selection_phone_text;
static selection_phone_text selection_phone_texts[2048];
static unsigned selection_phone_text_count;
static void selection_phone_font(CPU *cpu,uint64_t node,float minimum,unsigned bit,unsigned header){
    if(rd64(node)!=GVA(0x141DED7D8)||rd8(node+0x40e))return;
    uint32_t id=rd32(node+0x1e4);unsigned i=0;
    for(;i<selection_phone_text_count;++i)
        if(selection_phone_texts[i].node==node&&selection_phone_texts[i].id==id)break;
    unsigned enabled=selection_fix_on(bit);
    ui_row_saved *row=ui_row_remember(node,0);
    if(i==selection_phone_text_count){
        if(!enabled||i==2048)return;
        float font=rdss(node+0x3a0);
        selection_phone_texts[selection_phone_text_count++]=(selection_phone_text){node,id,font,row&&row->active?row->size:font,bit};
    }
    selection_phone_text *saved=&selection_phone_texts[i];
    law_photo_saved *box=law_photo_remember(node);if(!box)return;
    float target=enabled?fmaxf(saved->font,minimum):applied_scale>100?saved->font:saved->desktop;
    if(enabled){
        float w=box->base.w,h=box->base.h;
        if(header){w=fmaxf(1,w-6);h=fmaxf(h,24);}
        const char *label=law_photo_name(node);
        if(bit==SELECTION_FIX_Q31&&label&&!strcmp(label,"TEXT_CITIZENS_COUNT")&&law_photo_ancestor(node,"CitizensCount"))h=fmaxf(h,24);
        law_photo_size(cpu,node,w,h);
        /* Measure after changing the font, then fit a single line to its real cell.
         * Wrapped paragraphs keep their native wrapping and are not selected here. */
        float ink=rdss(node+0x4d0),current=rdss(node+0x3a0);
        if(ink>0&&current>0)target=fminf(target,fmaxf(8,floorf(current*w/ink*4)/4));
        target=fminf(target,h/1.15f);
        if(header){
            float line=fminf(h,ceilf(target*1.15f));law_photo_size(cpu,node,w,line);
            layout_position(cpu,node,box->base.x+3,box->base.y+fmaxf(0,(h-line)*.5f));
        }
    }else law_photo_restore(cpu,node);
    if(fabsf(rdss(node+0x3a0)-target)>.01f){
        call_value(cpu,UINT64_C(0x140FB3C50),node,0);wrss(node+0x3a0,target);
        call_value(cpu,UINT64_C(0x140FB4090),node,0);
    }
    /* The older survey checks these values for external game edits. Mark this recipe's
     * writes as applied so its original desktop snapshot is never replaced by our fit. */
    if(row&&row->active){row->applied_size=target;row->applied_width=rdss(node+0x210);row->applied_height=rdss(node+0x214);}
}
/* TABLE height includes its generated header. Round the body viewport to whole
 * native rows: 154 - 33 = 121 previously cut the fifth 26-unit row by nine. */
static void selection_phone_group_rows(CPU *cpu,uint64_t group){
    uint64_t table=selection_named_child(group,"TABLE"),buttons=selection_named_child(group,"BUTTONS");
    uint64_t bar=selection_named_child(group,"SCROLL_BAR");
    if(!table||!buttons)return;
    mobile_layout *tb=remember_layout(table),*bb=remember_layout(buttons);
    if(!tb||!bb)return;
    if(!selection_fix_on(SELECTION_FIX_Q16)){
        /* phone_list_contents already restored the live table and scrollbar. */
        layout_position(cpu,buttons,bb->x,bb->y);return;
    }
    uint64_t container=rd64(table+0x220),header=container?selection_named_child(container,"background"):0;
    float head=header?rdss(header+0x104):33;
    if(!(head>0&&head<64))head=33;
    uint64_t page=rd64(group+0x230);
    float ceiling=fmaxf(154,268-(page?rdss(page+0xc4):56)-bb->h-8);
    float wanted=fmaxf(0,fminf(tb->h,154)-head),body=0,minimum=fmaxf(26,rdss(table+0x460));
    uint64_t rows=rd64(table+0x2f0);unsigned count=rd32(table+0x2f8);
    if(count>4096)count=0;
    for(unsigned i=0;i<64&&body<wanted;++i){
        uint64_t row=rows&&i<count?rd64(rows+8*i):0;
        float step=row?rdss(row+52):minimum;
        if(!isfinite(step)||step<minimum)step=minimum;
        if(head+body+step>ceiling)break;
        body+=step;
    }
    if(!(body>0))return;
    float height=head+body;
    law_photo_size(cpu,table,tb->w,height);
    layout_position(cpu,buttons,bb->x,bb->y+height-fminf(tb->h,154));
    if(bar){
        mobile_layout *base=remember_layout(bar);
        if(base)law_photo_size(cpu,bar,height/.9f+20,base->h);
        phone_scroll_refresh(cpu,bar);
    }
}
static void selection_phone_node(CPU *cpu,uint64_t node,const char *name){
    if(!law_photo_ancestor(node,"EXT_SELECTION_PANEL"))return;
    for(uint64_t p=node,depth=0;p&&depth<32;++depth,p=rd64(p+0x230))if(rd32(p+0x1e0)&2)return;
    if(name&&!strcmp(name,"EXT_MULTIPLE_SELECTION_CITIZEN_DETAILS"))selection_phone_group_rows(cpu,node);
    if(name&&!strcmp(name,"CitizensCount")&&law_photo_ancestor(node,"EXT_WORKERS_DETAILS")){
        law_photo_saved *base=law_photo_remember(node);
        uint64_t parent=rd64(node+0x230),table=selection_named_child(parent,"TABLE");
        if(base){
            if(selection_fix_on(SELECTION_FIX_Q31))law_photo_size(cpu,node,base->base.w,24);
            else law_photo_restore(cpu,node);
        }
        mobile_layout *tb=table?remember_layout(table):NULL;
        if(tb){
            layout_position(cpu,table,tb->x,selection_fix_on(SELECTION_FIX_Q31)?tb->y+10:tb->y);
            if(selection_fix_on(SELECTION_FIX_Q31))law_photo_size(cpu,table,rdss(table+0x210),fminf(144,rdss(table+0x214)));
        }
    }
    uint64_t group=law_photo_ancestor(node,"EXT_MULTIPLE_SELECTION_CITIZEN_DETAILS");
    uint64_t table=0;
    for(uint64_t p=rd64(node+0x230),depth=0;p&&depth<10;++depth,p=rd64(p+0x230))
        if(rd64(p)==GVA(0x141DE15E0)){table=p;break;}
    /* Header text -> native button -> cell -> background -> table container.
     * Select by this structure, including unnamed columns on every citizen table. */
    uint64_t button=rd64(node+0x230),cell=button?rd64(button+0x230):0;
    uint64_t background=cell?rd64(cell+0x230):0;
    unsigned header=table&&button&&rd64(button)==GVA(0x141D79F78)&&background&&
        law_photo_name(background)&&!strcmp(law_photo_name(background),"background");
    if(group&&rd64(node)==GVA(0x141DED7D8))selection_phone_font(cpu,node,18,SELECTION_FIX_Q16,header);
    else if(header&&law_photo_ancestor(node,"EXT_WORKERS_DETAILS"))selection_phone_font(cpu,node,16,SELECTION_FIX_Q18,1);
    else if(name&&law_photo_ancestor(node,"GENERATOR_SUBPANEL")&&
        (!strcmp(name,"overdrive_tag")||!strcmp(name,"TEXT_ACTIVATION_COST")||!strcmp(name,"TEXT_GENERATOR_UPKEEP")||
         !strcmp(name,"HeatLevelsHeader")||!strcmp(name,"STRESS_TEXT")||!strcmp(name,"temperature_overlay_tag")))
        selection_phone_font(cpu,node,16,SELECTION_FIX_Q30,0);
    else if(name&&((!strcmp(name,"TEXT")&&law_photo_ancestor(node,"TAB_HEADER_LAYOUT"))||
        !strcmp(name,"TEXT_CITIZENS_COUNT")||!strcmp(name,"TEXT_CITIZENS_AVAILABLE_COUNT")||!strcmp(name,"CITIZENS_NAME_TEXT")))
        selection_phone_font(cpu,node,16,SELECTION_FIX_Q31,0);
}
static uint64_t selection_phone_find(uint64_t node,unsigned depth,unsigned *budget){
    if(!node||depth>16||!*budget||(rd32(node+0x1e0)&2))return 0;
    --*budget;const char *name=law_photo_name(node);
    if(name&&!strcmp(name,"EXT_TAB_CITIZEN_LIST"))return node;
    unsigned count=0;
    for(uint64_t child=rd64(node+0x220);child&&count++<128;child=rd64(child+0x240)){
        uint64_t found=selection_phone_find(child,depth+1,budget);if(found)return found;
    }
    return 0;
}
static void selection_phone_dimensions(uint64_t root,float *w,float *h){
    if(!selection_fix_on(SELECTION_FIX_Q16))return;
    unsigned budget=512;
    uint64_t page=selection_phone_find(root,0,&budget);
    if(page){
        /* Only the currently selected citizen group, not a dormant template. */
        for(uint64_t p=page,depth=0;p&&p!=root&&depth<16;++depth,p=rd64(p+0x230))
            if(rd32(p+0x1e0)&2)return;
        *w=342;*h=268;
        /* Reuse the existing population-fold mechanism: its overview otherwise draws
         * over the newly readable group rows, as in S10. It restores on closing. */
        selection_cover_pass=ui_pass;
    }
}
static float selection_phone_extent(uint64_t node,float extent){
    const char *name=law_photo_name(node);
    if(selection_fix_on(SELECTION_FIX_Q30)&&law_photo_ancestor(node,"GENERATOR_SUBPANEL")&&name&&
       !strcmp(name,"EXT_TAB_GENERATOR"))return 336;
    if(selection_fix_on(SELECTION_FIX_Q30)&&law_photo_ancestor(node,"GENERATOR_SUBPANEL")&&name&&
       !strcmp(name,"EXT_TAB_STEAM_DISTRIBUTION"))return 400;
    return extent;
}
