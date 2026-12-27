/* U17/U18: restore/apply through the readability transaction. All measurements
 * are final canvas units; keep the tiles and bottom HUD at their native positions. */
static void phone_construction_node(CPU *cpu,uint64_t node,const char *name){
    if(!name||phone_a_late||!phone_ui_fix(PHONE_BUILD_TABS)||!law_photo_ancestor(node,"EXT_CONSTRUCTION_PANEL"))return;
    if(!strcmp(name,"BUILDING_TABS_PANEL")){
        uint64_t buttons[32],texts[32];
        unsigned count=0,n=0;float factor=1.4f;
        for(uint64_t c=rd64(node+0x220);c&&n++<32;c=rd64(c+0x240)){
            if((rd32(c+0x1e0)&2)||rd64(c)!=GVA(0x141D79F78))continue;
            uint64_t t=law_photo_child(c,"TEXT");if(!t)continue;
            unsigned i=count++;buttons[i]=c;texts[i]=t;
            /* Evaluate the label at the normal .8 phone scale, before the
             * native row-fit transform shrinks all ten unlocked categories. */
            float ink=rdss(t+0x4d0)*.8f,available=84-40.f/3.51f;
            if(ink>0)factor=fminf(factor,available/ink);
        }
        if(!count)return;
        factor=fmaxf(1.2f,factor);
        /* Expand the native tab clip upwards before moving its child panel back
         * to the same canvas origin. Otherwise the extra hit/paint area is masked. */
        uint64_t clip=rd64(node+0x230);float cr[4],cx,cy,nr[4],nx,ny;
        phone_review_save(clip);phone_review_save(node); /* both as authored before they are measured */
        phone_a_rect(node,nr,&nx,&ny);phone_a_rect(clip,cr,&cx,&cy);
        float hr[4],hx,hy;phone_a_rect(rd64(clip+0x230),hr,&hx,&hy);
        /* Header is a stable native origin; queued clip size callbacks can
         * temporarily publish the old actual height after our requested size. */
        float bottom=hr[1]+30.7f*hy,top=bottom-27.35f;
        float canvas=rdss(GVA(0x142980E60)),span=2*screen_canvas_right()-canvas-64;
        float gap=16.f/3.51f,cells[32],slack[32],total=count*84.f,spare=0;
        /* Reduce the entire row before shrinking cells. Borrow width from short
         * labels rather than clipping the longest Russian single-word label. */
        if(total>span)factor=1.2f;
        for(unsigned i=0;i<count;++i){
            float need=rdss(texts[i]+0x4d0)*.8f*factor+24.f/3.51f+gap;
            cells[i]=84;slack[i]=fmaxf(0,84-need);spare+=slack[i];
        }
        float excess=fmaxf(0,total-span);
        if(excess>0){
            for(unsigned i=0;i<count;++i)
                cells[i]-=spare>excess?excess*slack[i]/spare:excess/count;
            total=span;
        }
        phone_a_absolute(cpu,clip,(canvas-span)*.5f-8,top,span+16,hr[1]+44*hy-top,cx,cy);
        phone_a_absolute(cpu,node,nr[0],nr[1],nr[2]-nr[0],nr[3]-nr[1],nx,ny);
        float cursor=(canvas-total)*.5f;
        for(unsigned i=0;i<count;++i){
            uint64_t c=buttons[i],t=texts[i];
            float w=cells[i]-gap,left=cursor+gap*.5f;cursor+=cells[i];
            phone_a_absolute(cpu,c,left,top,w,27.35f,w/rdss(c+0x100),27.35f/rdss(c+0x104));
            unsigned children=0;
            for(uint64_t p=rd64(c+0x220);p&&children++<32;p=rd64(p+0x240)){
                const char *pn=law_photo_name(p);
                if(pn&&!strncmp(pn,"TAB_",4))
                    /* The native plate texture includes transparent vertical
                     * padding. Its ink fills the new 30-unit hit allocation. */
                    phone_review_rect(cpu,p,-6,32.15f,117,34.3f);
            }
            if(phone_review_save(t)){
                float tw=(w-24.f/3.51f)/.8f,font=rdss(t+0x3a0)*factor;
                ui_row_rebuild(cpu,t,font,tw,0,1);
                float h=rdss(t+0x4d4)*.8f,ink=rdss(t+0x4d0)*.8f;
                phone_a_absolute(cpu,t,left+fmaxf(12.f/3.51f,(w-ink)*.5f),bottom-(27.35f+h)*.5f,w-24.f/3.51f,h,.8f,.8f);
            }
        }
    }else if(!strcmp(name,"TEXT")){
        uint64_t parent=rd64(node+0x230);const char *pn=law_photo_name(parent);
        if(!pn||strcmp(pn,"BUILDING_BUTTON"))return;
        phone_review_saved *saved=phone_review_save(node);if(!saved)return;
        float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
        float nsx=saved->before[2],nsy=saved->before[3];
        /* Identity-scoped authored slot, never a replayed/adapted position. */
        float left=x+sx*(saved->authored_pos[0]+rdss(node+0xd0)*nsx);
        float top=y+sy*(saved->authored_pos[1]+rdss(node+0xd4)*nsy);
        sx*=nsx;sy*=nsy;
        float font=saved->before[6]*1.15f,w=saved->before[4];
        ui_row_rebuild(cpu,node,font,w,0,1);
        /* Authored docked labels can have negative nominal heights. Give every
         * tile the same positive two-line allocation, centred by native text. */
        float ink=rdss(node+0x4d0);
        phone_a_absolute(cpu,node,left+fmaxf(0,(w-ink)*.5f)*sx,top,w*sx,font*2.7f*sy,sx,sy);
    }
}
