/* UI200 batch A. Runs inside the readability transaction: its existing restore
 * pass restores these nodes before the native canvas recipes on the next frame.
 * Coordinates passed to a_absolute are canvas coordinates, including pivots. */
static unsigned phone_a_late;
static void phone_a_absolute(CPU *cpu,uint64_t node,float left,float top,float w,float h,float sx,float sy){
    float x,y,px,py;parent_transform(node,&x,&y,&px,&py);
    if(px<=0||py<=0||sx<=0||sy<=0)return;
    phone_review_box(cpu,node,(left-x)/px,(top-y)/py,w/sx,h/sy,sx/px,sy/py);
}
static void phone_a_rect(uint64_t node,float r[4],float *sx,float *sy){
    float x,y;parent_transform(node,&x,&y,sx,sy);
    r[0]=x+*sx*(rdss(node+0xc0)+rdss(node+0xd0)*rdss(node+0xf0));
    r[1]=y+*sy*(rdss(node+0xc4)+rdss(node+0xd4)*rdss(node+0xf4));
    *sx*=rdss(node+0xf0);*sy*=rdss(node+0xf4);
    r[2]=r[0]+*sx*rdss(node+0x100);r[3]=r[1]+*sy*rdss(node+0x104);
}
/* Map selection keeps the city and expedition templates alive together.
 * Choose the visible clip pair after every switch or opening animation. */
static uint64_t phone_a_site_card(uint64_t node,unsigned depth,unsigned *budget){
    if(depth>10||!*budget||!phone_review_node(node)
       ||((rd32(node+0x30)|rd32(node+0x1e0)|rd8(node+0x34))&2))return 0;
    --*budget;
    if(law_photo_child(node,"header_clip")&&law_photo_child(node,"backgrounbd_clip"))return node;
    unsigned n=0;
    for(uint64_t c=rd64(node+0x220);c&&n++<128&&*budget;c=rd64(c+0x240)){
        uint64_t card=phone_a_site_card(c,depth+1,budget);if(card)return card;
    }
    return 0;
}
static void phone_a_node(CPU *cpu,uint64_t node,const char *name){
    if(!name||(phone_a_late&&strcmp(name,"EXT_WORLD_MAP_SELECTION_PANEL")))return;
    float width=rdss(GVA(0x142980E60)),height=rdss(GVA(0x142980E64));
    float r[4],sx,sy;uint64_t parent=rd64(node+0x230);
    const char *pn=parent?law_photo_name(parent):NULL;
    if(!strcmp(name,"DESCRIPTION_TEXT")&&law_photo_ancestor(node,"EXT_DILEMMA_PANEL"))
        atomic_store(&phone_a_story_height,fmaxf(24,rdss(node+0x4d4)+24));
    if(phone_ui_fix(PHONE_A_U11)&&law_photo_ancestor(node,"EXT_ECONOMY_HOUSING_SUBPANEL")
       &&law_photo_ancestor(node,"HOUSES_LAYOUT")){
        if(pn&&!strcmp(pn,"HOUSES_LAYOUT")){
            unsigned index=0,n=0;
            for(uint64_t c=rd64(parent+0x220);c&&c!=node&&n++<64;c=rd64(c+0x240))
                if(!(rd32(c+0x1e0)&2))++index;
            phone_review_box(cpu,node,rdss(node+0xc0),index*152,320,132,rdss(node+0xf0),rdss(node+0xf4));
        }else if(!strcmp(name,"BUILDING_COUNT")){
            if(phone_review_save(node)){
                ui_row_rebuild(cpu,node,rdss(node+0x3a0),210,0,1);
                phone_review_box(cpu,node,95,2,210,fmaxf(32,rdss(node+0x4d4)),1,1);
            }
        }else if(!strcmp(name,"inhabitants_tag"))phone_review_box(cpu,node,98,58,210,32,1,1);
        else if(!strcmp(name,"INHABITANTS_COUNT"))phone_review_box(cpu,node,116,94,180,32,1,1);
        else if(!strcmp(name,"inhabitants_icon"))phone_review_box(cpu,node,95,99,19,21,1,1);
    }
    if(phone_ui_fix(PHONE_A_U12)&&!strcmp(name,"PLACE_ROW_ELEMENT")
       &&law_photo_ancestor(node,"EXT_ECONOMY_STEEL_SUBPANEL")){
        float top=0;unsigned n=0;
        for(uint64_t c=rd64(parent+0x220);c&&c!=node&&n++<256;c=rd64(c+0x240)){
            if(rd32(c+0x1e0)&2)continue;
            unsigned b=128;uint64_t t=ui_find_named(c,"PLACE_NAME",0,&b);
            top+=fmaxf(56,t?rdss(t+0x4d4)+12:56);
        }
        unsigned b=128;uint64_t t=ui_find_named(node,"PLACE_NAME",0,&b);
        float h=fmaxf(56,t?rdss(t+0x4d4)+12:56);
        phone_review_box(cpu,node,0,top,rdss(node+0x100),h,1,1);
        uint64_t bg=law_photo_child(node,"row_background"),line=law_photo_child(node,"row_underscore");
        if(bg)phone_review_box(cpu,bg,-4,0,rdss(bg+0x100),h,1,1);
        if(line)phone_review_box(cpu,line,-1,h-3,rdss(line+0x100),rdss(line+0x104),1,1);
    }
    if(phone_ui_fix(PHONE_A_U08)&&!strcmp(name,"TECH_NAME")&&pn&&!strcmp(pn,"TECH_ENTRY")
       &&law_photo_ancestor(node,"EXT_SOCIOTECH_PANEL")){
        uint64_t root=law_photo_ancestor(node,"EXT_SOCIOTECH_PANEL");unsigned b=2000;
        uint64_t info=ui_find_named(root,"INFO_PANEL",0,&b);
        uint64_t clip=law_photo_ancestor(node,"TreeClip");float er[4],cr[4],a,c;
        phone_a_rect(parent,er,&a,&c);if(clip)phone_a_rect(clip,cr,&a,&c);
        if(info&&clip&&ui_visible_chain(info)&&(er[0]+er[2])*.5f>cr[0]+8
           &&(er[0]+er[2])*.5f<cr[2]-8&&(er[1]+er[3])*.5f>cr[1]
           &&(er[1]+er[3])*.5f<cr[3]){
            phone_a_rect(node,r,&sx,&sy);float left=34,w=96;
            if(phone_review_save(node)){
                ui_row_rebuild(cpu,node,rdss(node+0x3a0),w/sx,0,1);
                phone_a_absolute(cpu,node,left,r[1],w,rdss(node+0x4d4)*sy,sx,sy);
            }
        }
    }
    if(phone_ui_fix(PHONE_A_U19)&&!strcmp(name,"EXT_WORLD_MAP_SELECTION_PANEL")){
        phone_review_save(node); /* as authored before its cards are measured */
        unsigned b=1500;uint64_t card=phone_a_site_card(node,0,&b);
        uint64_t bg=card?law_photo_child(card,"backgrounbd_clip"):0,header=card?law_photo_child(card,"header_clip"):0;
        if(bg&&header){
            float br[4],hr[4],a,c;phone_a_rect(bg,br,&a,&c);phone_a_rect(header,hr,&a,&c);
            float lo=fminf(br[1],hr[1]),hi=fmaxf(br[3],hr[3]),span=hi-lo;
            phone_a_rect(node,r,&sx,&sy);
            if(span<=0||height<=16)return;
            float fit=fminf(1,(height-16)/span);
            float top=fmaxf(8,fminf(lo,height-8-span*fit))-(lo-r[1])*fit;
            phone_a_absolute(cpu,node,r[0],top,(r[2]-r[0])*fit,(r[3]-r[1])*fit,sx*fit,sy*fit);
            phone_review_saved *saved=phone_review_save(node);
            if(saved){
                float x,y,px,py;parent_transform(node,&x,&y,&px,&py);
                if(px>0&&py>0){saved->pin=0x80;saved->left=(r[0]-x)/px;saved->top=(top-y)/py;
                    saved->pin_sx=sx*fit/px;saved->pin_sy=sy*fit/py;}
            }
        }
    }
    (void)width;
}

/* UI200 batch B shares the pre-native readability transaction. All text is
 * measured by the original font renderer; wrapping never lowers the font floor. */
typedef struct {
    uint64_t node,columns[32];uint32_t id,header,body,fonts[32][2];unsigned count,enlarged;float maximum,inner[2][2];
} phone_b_table_saved;
static phone_b_table_saved phone_b_tables[128];
UI_TABLE(phone_b_table_table,"btables",phone_b_tables,NULL);
/* UITable rebuilds cells from its column descriptors: +88/+8c are integer
 * header/body overrides, +3f0/+3f4 the defaults. Native 141099D44/14109A69A
 * consume these values. Keep its own row measurement and scrolling machinery. */
/* The container and the scroll pane that the table creates. */
static uint64_t phone_b_table_inner(uint64_t table,unsigned pane){
    uint64_t node=rd64(table+0x220);
    if(pane&&node)for(node=rd64(node+0x220);node&&rd64(node)!=GVA(0x141DA74C8);)node=rd64(node+0x240);
    return node;
}
/* Leaving 200%: the table gives the two their actual size, but keeps our requested one, and the rows that it has built
 * with our descriptors, also just now for a panel opened after the change, keep our font. */
static void phone_b_table_restore(CPU *cpu,uint64_t table,const phone_b_table_saved *s,unsigned enlarged){
    for(unsigned pane=0;pane<2;++pane){
        uint64_t node=phone_b_table_inner(table,pane);
        if(node&&s->inner[pane][0]>=0){wrss(node+0x210,s->inner[pane][0]);wrss(node+0x214,s->inner[pane][1]);}
    }
    uint64_t rows=rd64(table+0x2f0),columns=rd64(table+0x2a8);unsigned count=rd32(table+0x2f8),known=rd32(table+0x2b0);
    if(!rows||count>4096||!columns||known>32)return;
    for(unsigned n=0;n<count;++n){
        uint64_t row=rd64(rows+8*n),cells=row?rd64(row+72):0;
        if(cells&&rd32(row+80)<=known)for(unsigned j=0;j<rd32(row+80);++j){
            uint64_t cell=rd64(cells+8*j),column=rd64(columns+8*j),text=cell?rd64(cell+8):0;
            if(!text||!column||rd64(text)!=GVA(0x141DED7D8)||fabsf(rdss(text+0x3a0)-enlarged)>.01f)continue;
            int32_t font=(int32_t)rd32(column+0x8c);if(font<0)font=(int32_t)s->body;
            if(font>0)ui_row_rebuild(cpu,text,font,rdss(text+0x37c),rdss(text+0x380),rd8(text+0x384));
        }
    }
}
static float phone_b_table_source(CPU *cpu,uint64_t table,float minimum){
    unsigned house=law_photo_ancestor(table,"EXT_RESIDENTS_DETAILS")!=0;
    unsigned generator=law_photo_ancestor(table,"EXT_TAB_STEAM_DISTRIBUTION")!=0;
    if(!house&&!generator)return minimum;
    uint32_t id=rd32(table+0x1e4);int i=ui_table_find(&phone_b_table_table,table,id);
    if(i<0)i=ui_table_add(&phone_b_table_table,table,id,&(phone_b_table_saved){.node=table,.id=id,.header=rd32(table+0x3f0),.body=rd32(table+0x3f4),.maximum=rdss(table+0x464),.inner={{-1,-1},{-1,-1}}});
    if(i<0)return minimum;
    phone_b_table_saved *s=&phone_b_tables[i];
    unsigned enabled=applied_scale>=200&&phone_ui_fix(house?PHONE_B_U13:PHONE_B_U22);
    /* Native row sizing clamps between +460 and +464. Generator rows have an
     * authored maximum of 29, which otherwise defeats the larger minimum. */
    float target=enabled?fmaxf(minimum,house?32.5f:40):minimum;
    wrss(table+0x464,enabled?fmaxf(s->maximum,target):s->maximum);
    unsigned header=enabled?15:s->header,body=enabled?(house?13:16):s->body;
    wr32(table+0x3f0,header);wr32(table+0x3f4,body);
    uint64_t columns=rd64(table+0x2a8);unsigned count=rd32(table+0x2b0);
    if(columns&&count<=32)for(unsigned j=0;j<count;++j){
        uint64_t column=rd64(columns+8*j);if(!column)continue;
        unsigned k=0;for(;k<s->count;++k)if(s->columns[k]==column)break;
        if(k==s->count){if(k==32)continue;s->columns[k]=column;
            s->fonts[k][0]=rd32(column+0x88);s->fonts[k][1]=rd32(column+0x8c);++s->count;}
        wr32(column+0x88,enabled?header:s->fonts[k][0]);
        wr32(column+0x8c,enabled?body:s->fonts[k][1]);
    }
    if(enabled&&!s->enlarged)for(unsigned pane=0;pane<2;++pane){
        uint64_t node=phone_b_table_inner(table,pane);
        if(node){s->inner[pane][0]=rdss(node+0x210);s->inner[pane][1]=rdss(node+0x214);}
    }
    if(!enabled&&s->enlarged)phone_b_table_restore(cpu,table,s,house?13:16);
    s->enlarged=enabled;
    return target;
}
static void phone_b_text(CPU *cpu,uint64_t node,float font,float x,float y,float w,float h){
    if((rd64(node)!=GVA(0x141DED7D8)&&rd64(node)!=GVA(0x141DAD740))||rd8(node+0x40e))return;
    if(!phone_review_save(node))return;
    phone_review_box(cpu,node,x,y,w,h,1,1);
    ui_row_rebuild(cpu,node,font,w,0,1);
    phone_review_saved *saved=phone_review_save(node);
    if(saved){saved->pin=0x80;saved->left=x;saved->top=y;saved->pin_sx=saved->pin_sy=1;}
}
/* Centre the native glyph run in its own slot. A long indivisible label
 * can be condensed horizontally without reducing the cap height. */
static void phone_b_center(CPU *cpu,uint64_t node,float font,float center,float top,float width,unsigned lines){
    if(rd8(node+0x40e)||!phone_review_save(node))return;
    float wrap=lines==1?512:width;
    ui_row_rebuild(cpu,node,font,wrap,0,1);
    /* The native renderer reports one font-size of height per line. A
     * three-word concern may still need three lines at 125% width. */
    while(lines>1&&rdss(node+0x4d4)>font*(lines+.25f)&&wrap<512){
        wrap=fminf(512,wrap*1.25f);
        ui_row_rebuild(cpu,node,font,wrap,0,1);
    }
    float ink=fmaxf(1,rdss(node+0x4d0));
    float w=ink+2,sx=fminf(1,width/w),left=center-w*sx*.5f;
    phone_review_box(cpu,node,left,top,w,fmaxf(font*1.4f,rdss(node+0x4d4)+2),sx,1);
    phone_review_saved *saved=phone_review_save(node);
    saved->pin=0x80;saved->left=left;saved->top=top;saved->pin_sx=sx;saved->pin_sy=1;
}
static void phone_b_node(CPU *cpu,uint64_t node,const char *name){
    if(fp_port_setting_get(FP_SETTING_UI_SCALE)<200)return;
    if(phone_a_late&&!((law_photo_ancestor(node,"TABLE")||(name&&!strcmp(name,"TABLE")))&&(law_photo_ancestor(node,"EXT_RESIDENTS_DETAILS")||law_photo_ancestor(node,"EXT_TAB_STEAM_DISTRIBUTION"))))return;
    if(!name)name="";
    uint64_t parent=rd64(node+0x230);const char *pn=parent?law_photo_name(parent):NULL;
    uint64_t type=rd64(node);
    unsigned text=type==GVA(0x141DED7D8)||type==GVA(0x141DAD740);
    if(phone_ui_fix(PHONE_B_U01)&&(law_photo_ancestor(node,"EXT_LOAD_GAME_PANEL")||law_photo_ancestor(node,"EXT_LOADGAME_PANEL")||law_photo_ancestor(node,"EXT_INGAME_MENU_LOADGAME_PANEL"))){
        if(!strcmp(name,"SAVESLOT")){
            unsigned index=0,n=0;
            for(uint64_t c=rd64(parent+0x220);c&&c!=node&&n++<128;c=rd64(c+0x240))
                if(!(rd32(c+0x1e0)&2))++index;
            phone_review_box(cpu,node,0,index*86,421,82,1,1);
        }else if(!strcmp(name,"SAVENAME_TEXT"))phone_b_text(cpu,node,18,0,0,399,24);
        else if(!strcmp(name,"SCENARIO_TEXT")||!strcmp(name,"SAVETIME_TEXT")){
            phone_b_text(cpu,node,18,0,!strcmp(name,"SCENARIO_TEXT")?25:51,399,26);
            /* Render command 0x18 owns the multiplied RGBA at +120. Command
             * 0x17 updates the independent additive channel at +110. */
            phone_review_saved *saved=phone_review_save(node);
            if(saved){
                /* Queued like positions: after the first pass the live colour is ours. */
                if(!saved->color_known)memcpy(saved->color,(const void*)(uintptr_t)(node+0x120),sizeof(saved->color));
                saved->color_owned=saved->color_known=1;
                _Alignas(16) float tint[4]={1,1,1,184.f/255.f};
                call(cpu,UINT64_C(0x140EC3C40),node,tint,0,0,0);
            }

        }
    }
    if(applied_scale<200)return;
    if(phone_ui_fix(PHONE_B_U06)&&!strcmp(name,"TECH_NAME")&&law_photo_ancestor(node,"GOAL_ENTRY")){
        /* DESCRIPTION is the existing caption plate below each Roman numeral. */
        phone_b_center(cpu,node,17,48,1,91,2);
        uint64_t plate=parent;
        if(plate){phone_review_saved *s=phone_review_save(plate);
            if(s){phone_review_box(cpu,plate,-29,78,96,50,1,1);
                s->pin=0x80;s->left=-29;s->top=78;s->pin_sx=s->pin_sy=1;}}
        const char *parts[]={"blur","bg","stroke"};
        for(unsigned j=0;j<3;++j){uint64_t p=law_photo_child(plate,parts[j]);
            if(p)phone_review_box(cpu,p,-4,0,104,50,1,1);}
    }
    if(phone_ui_fix(PHONE_B_U10)&&!strcmp(name,"RATIO_TEXT")&&law_photo_ancestor(node,"STORAGE_ELEMENT")
       &&law_photo_ancestor(node,"EXT_ECONOMY_COAL_SUBPANEL")){
        /* The compact storage element contributes .68 to the final transform. */
        phone_b_text(cpu,node,30,-21,6,150,42);
    }
    if(phone_ui_fix(PHONE_B_U13)&&law_photo_ancestor(node,"EXT_RESIDENTS_DETAILS")){
        if(!strcmp(name,"TABLE")&&type==GVA(0x141DE15E0)){
            phone_table_rows(cpu,node);phone_review_size(cpu,node,311,136);
        }else if(pn&&!strcmp(pn,"TABLE")&&type==GVA(0x141D78A60))phone_review_size(cpu,node,311,136);
        else if(type==GVA(0x141DA74C8)&&law_photo_ancestor(node,"TABLE"))phone_review_size(cpu,node,311,97.5f);
        else if(!strcmp(name,"BUTTONS")){
            phone_review_box(cpu,node,0,164,331,30,1,1);
            phone_review_saved *s=phone_review_save(node);
            if(s){s->pin=0x80;s->left=0;s->top=164;s->pin_sx=s->pin_sy=1;}
        }
        else if(text&&law_photo_ancestor(node,"TABLE")){
            uint64_t row=law_photo_ancestor(node,"row");
            phone_review_saved *s=phone_review_save(node);
            if(s&&pn&&!strcmp(pn,"row")&&fabsf(s->before[0])<.01f)
                phone_b_text(cpu,node,13,18,0,97,32.5f);
            else if(s&&!row&&law_photo_ancestor(node,"background")&&fabsf(s->before[4]-115)<.01f)
                phone_b_text(cpu,node,15,18,0,97,24);
            else if(s)ui_row_rebuild(cpu,node,row?13:15,rdss(node+0x210),0,1);
        }
    }
    uint64_t citizen=law_photo_ancestor(node,"CITIZEN_SUBPANEL");
    if(citizen){
        unsigned b=512;uint64_t dismantle=ui_find_named(citizen,"DISMANTLE_BUTTON",0,&b);
        unsigned automaton=dismantle&&ui_visible_chain(dismantle);
        if(phone_ui_fix(automaton?PHONE_B_U16:PHONE_B_U25)){
            if(text&&law_photo_ancestor(node,"Activity")){
                unsigned header=!strcmp(name,"activity_header");
                phone_b_center(cpu,node,header?24:27,68,header?-10:11,93,header?1:2);
            }else if(text&&law_photo_ancestor(node,"CONCERN_PANEL")){
                unsigned header=!strcmp(name,"concern_header");
                phone_b_center(cpu,node,header?24:27,65,header?-10:9,header?96:92,header?1:2);
            }else if(automaton&&!strcmp(name,"dismantle_text"))
                phone_b_center(cpu,node,15,15,23,60,1);
            else if(text&&law_photo_ancestor(node,"EXT_CITIZEN_STATE_DETAILS")){
                float center=rdss(parent+0x100)*.5f;
                if(pn&&(!strcmp(pn,"WORK_PLACE_BUTTON")||!strcmp(pn,"LIVING_PLACE_BUTTON"))){
                    unsigned header=!strcmp(name,"button_header");
                    phone_b_center(cpu,node,header?24:27,41,header?-38:80,automaton?240:111,header?1:2);
                }else if(!strcmp(name,"CITIZEN_NAME")&&pn&&!strcmp(pn,"CITIZEN_ELEMENT"))
                    phone_b_center(cpu,node,27,70,0,108,1);
                else if(!strcmp(name,"header")&&law_photo_ancestor(node,"FAMILY_PANEL"))
                    phone_b_center(cpu,node,24,center,-8,129,1);
                else if(!strcmp(name,"FAMILY_HEADER_TEXT"))phone_b_center(cpu,node,24,center,-16,300,1);
                else if(!strcmp(name,"status_header"))phone_b_center(cpu,node,24,center,-24,145,1);
                else if(!strcmp(name,"header"))phone_b_center(cpu,node,24,center,2,285,1);
                else if(!strcmp(name,"ILLNESS_DESCRIPTION_TEXT"))phone_b_center(cpu,node,27,center,28,296,2);
                else if(!strcmp(name,"EFFICIENCY_TEXT")||(pn&&!strcmp(pn,"LONELY"))){
                    phone_review_saved *saved=phone_review_save(node);
                    /* Queued like positions: after the first pass the live dock can be ours. */
                    if(saved&&!saved->dock_known){saved->saved_dock=rd32(node+0x138);saved->dock_known=1;}
                    if(saved&&saved->saved_dock&&!saved->undocked){
                        saved->undocked=1;call_value(cpu,UINT64_C(0x140EC39C0),node,0);
                    }
                    phone_b_center(cpu,node,27,!strcmp(name,"EFFICIENCY_TEXT")?165.5f:135,0,290,2);
                }
            }else if(pn&&!strcmp(pn,"FAMILY_PANEL")&&strstr(name,"_LIST")){
                phone_review_saved *base=phone_review_save(node);
                if(base){
                    unsigned columns=0,before=0,visited=0;
                    for(uint64_t c=rd64(parent+0x220);c&&visited++<16;c=rd64(c+0x240)){
                        if(!phone_review_widget(c)||!ui_visible_chain(c))continue;
                        const char *group=law_photo_name(c);
                        if(!group||!strstr(group,"_LIST"))continue;
                        int idx=phone_review_find(c);
                        phone_review_saved *other=idx>=0?&phone_review_nodes[idx]:NULL;
                        float y=other&&other->active?other->before[1]:rdss(c+0xc4);
                        float left=other&&other->active?other->before[0]:rdss(c+0xc0);
                        if(fabsf(y-base->before[1])<1){
                            ++columns;
                            if(left<base->before[0])++before;
                        }
                    }
                    float w=base->before[4];
                    float x=(rdss(parent+0x100)-columns*w)*.5f+before*w;
                    phone_review_box(cpu,node,x,base->before[1]+16,w,base->before[5],1,1);
                }
            }else if(!strcmp(name,"CITIZEN_ELEMENT")&&law_photo_ancestor(node,"FAMILY_PANEL")){
                if(phone_review_save(node))phone_review_size(cpu,node,137,28);
            }else if(pn&&(!strcmp(pn,"citizen_stats")||(!strcmp(name,"STATUS_PANEL")&&!strcmp(pn,"second_row")))){
                unsigned budget=600;
                uint64_t lonely=automaton?0:ui_find_named(citizen,"LONELY",0,&budget);
                unsigned relatives=lonely&&!ui_visible_chain(lonely);
                if(!strcmp(name,"second_row"))phone_review_box(cpu,node,25,automaton?62:106,281,200,1,1);
                else if(!strcmp(name,"separator"))phone_review_box(cpu,node,2.5f,automaton?235:(relatives?249:320),326,50,1,1);
                else if(!strcmp(name,"third_row"))phone_review_box(cpu,node,0,automaton?311:(relatives?274:360),331,60,1,1);
                else if(!strcmp(name,"STATUS_PANEL"))phone_review_box(cpu,node,82,relatives?44:154,117,60,1,1);
            }
        }
    }
    if(phone_ui_fix(PHONE_B_U22)&&law_photo_ancestor(node,"EXT_TAB_STEAM_DISTRIBUTION")){
        if(pn&&!strcmp(pn,"EXT_TAB_STEAM_DISTRIBUTION")){
            if(!strcmp(name,"balancebar_centering_element"))phone_review_box(cpu,node,8,8,331,50,1.26f,1.26f);
            else if(!strcmp(name,"STEAM_CONTROL"))phone_review_box(cpu,node,8,105,331,200,1.26f,1.26f);
        }else if(!strcmp(name,"TABLE")&&type==GVA(0x141DE15E0)){
            phone_review_saved *s=phone_review_save(node);
            if(s){phone_table_rows(cpu,node);phone_review_size(cpu,node,s->before[4],153);}
        }else if(pn&&!strcmp(pn,"TABLE")&&type==GVA(0x141D78A60))phone_review_size(cpu,node,311,153);
        else if(type==GVA(0x141DA74C8)&&law_photo_ancestor(node,"TABLE"))phone_review_size(cpu,node,311,120);
        else if(!strcmp(name,"BUTTON_ACTIVATE")){
            phone_review_box(cpu,node,19.525f,4,63,26,.65f,.65f);
            phone_review_saved *s=phone_review_save(node);
            if(s){s->pin=0x80;s->left=19.525f;s->top=4;s->pin_sx=s->pin_sy=.65f;}
        }else if(text){
            phone_review_saved *s=phone_review_save(node);
            if(s){float font=fmaxf(s->before[6],law_photo_ancestor(node,"TABLE")?15:19);
                if(!strcmp(name,"on_text")||!strcmp(name,"off_text")){
                    phone_b_center(cpu,node,25,!strcmp(name,"off_text")?-22:91,-3,51,1);return;
                }
                if(pn&&!strcmp(pn,"row")&&fabsf(s->before[0]-30)<1){
                    /* Keep the native name column left aligned. Fit a long
                     * translated name before the first switch caption. */
                    ui_row_rebuild(cpu,node,16,512,0,1);
                    float w=fmaxf(1,rdss(node+0x4d0)+2),sx=fminf(1,84/w);
                    phone_review_box(cpu,node,30,0,w,40,sx,1);
                    s->pin=0x80;s->left=30;s->top=0;s->pin_sx=sx;s->pin_sy=1;
                }else if(pn&&!strcmp(pn,"row")&&fabsf(s->before[0]-210)<1)
                    phone_b_text(cpu,node,16,227,0,83,40);
                else ui_row_rebuild(cpu,node,font,rdss(node+0x210),0,1);}
        }
    }
}

/* Menu screens deliberately retain the 100% reference canvas. Restrict this
 * walk to batch B so no in-city recipe is accidentally enabled in a menu. */
static void phone_b_menu(CPU *cpu,uint64_t node,unsigned depth,unsigned *budget){
    if(depth>40||!*budget||!phone_review_node(node)||((rd32(node+0x30)|rd32(node+0x1e0)|rd8(node+0x34))&2))return;
    --*budget;
    if(phone_review_widget(node))phone_b_node(cpu,node,law_photo_name(node));
    unsigned n=0;
    for(uint64_t c=rd64(node+0x220);c&&n++<512&&*budget;){
        if(!phone_review_node(c)||rd64(c+0x230)!=node)break;
        uint64_t next=rd64(c+0x240);phone_b_menu(cpu,c,depth+1,budget);c=next;
    }
    int i=phone_review_find(node);
    if(i>=0&&phone_review_nodes[i].active){
        phone_review_saved *s=&phone_review_nodes[i];
        for(unsigned j=0;j<phone_review_fields(node);++j)s->after[j]=rdss(node+phone_review_offsets[j]);
        if(phone_review_fields(node)==9)s->after_limit=rd8(node+0x384);
    }
}
