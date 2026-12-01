/* debug.fp.gesture: enabled hex bits 01 temperature, 02 build tabs/hold,
 * 04 road cursor, 08 worker counts, 10 passive HUD multitouch, 20 photo sliders.
 * Independent of g4's debug.fp.ui_fix. Called under input_mutex. */
static struct {uint32_t id;touch_rect bounds;unsigned flag,active;} gesture_targets[256];
static unsigned gesture_target_count;
static struct {uint32_t id;touch_rect bounds;unsigned active;} gesture_tabs[32];
static unsigned gesture_tab_count;
static struct {uint32_t id;unsigned row,side,seen;} gesture_workers[64];
static unsigned gesture_worker_count;
static int gesture_contains(touch_rect r,float x,float y){return x>=r.left&&x<=r.right&&y>=r.top&&y<=r.bottom;}
static touch_rect gesture_bounds(uint64_t node){
    float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
    float a=rdss(node+0xf0),b=rdss(node+0xf4),w=rdss(GVA(0x142980E60)),h=rdss(GVA(0x142980E64));
    if(w<=0||h<=0||sx*a<=0||sy*b<=0)return (touch_rect){1,1,0,0,0};
    float l=x+sx*(rdss(node+0xc0)+rdss(node+0xd0)*a),t=y+sy*(rdss(node+0xc4)+rdss(node+0xd4)*b);
    return (touch_rect){l/w,t/h,(l+rdss(node+0x100)*sx*a)/w,(t+rdss(node+0x104)*sy*b)/h,0};
}
static void gesture_snapshot_reset(void){
    gesture_target_count=gesture_tab_count=gesture_worker_count=0;
#ifdef __ANDROID__
    static uint64_t checked;uint64_t now=monotonic_ns();
    if(!checked||now-checked>UINT64_C(500000000)){
        char value[PROP_VALUE_MAX]={0};checked=now;
        gesture_fixes=__system_property_get("debug.fp.gesture",value)>0&&value[0]?(unsigned)strtoul(value,NULL,16):0x3f;
    }
#else
    const char *value=getenv("debug.fp.gesture");gesture_fixes=value&&*value?(unsigned)strtoul(value,NULL,16):0x3f;
#endif
}
static void gesture_touch_control(uint64_t node){
    const char *name=(const char*)(uintptr_t)rd64(node+0x1d8);
    if(!name||!ui_visible_chain(node))return;
    uint64_t parent=rd64(node+0x230);const char *pn=parent?(const char*)(uintptr_t)rd64(parent+0x1d8):NULL;
    unsigned flag=0,active=0;
    if((gesture_fixes&1)&&!strcmp(name,"TEMPERATURE_OVERLAY_BUTTON"))flag=1u<<16;
    if((gesture_fixes&2)&&law_photo_ancestor(node,"EXT_CONSTRUCTION_PANEL")){
        if(!strcmp(name,"BUILDING_BUTTON")||!strcmp(name,"BUILDING_SCROLL_PANE"))flag=1u<<17;
        if(pn&&!strcmp(pn,"BUILDING_TABS_PANEL")&&gesture_tab_count<32){
            unsigned i=gesture_tab_count++;gesture_tabs[i].id=rd32(node+0x1e4);
            gesture_tabs[i].bounds=gesture_bounds(node);gesture_tabs[i].active=0;flag=(1u<<17)|(1u<<20);
        }
    }
    if((gesture_fixes&8)&&pn&&!strcmp(pn,"EMPLOYEES_BUTTONS")
       &&law_photo_child(parent,"TEXT_CITIZENS_COUNT")
       &&(!strcmp(name,"BUTTON_MINUS")||!strcmp(name,"BUTTON_PLUS"))&&setting_target_count<128&&gesture_worker_count<64){
        unsigned r=0;for(;r<setting_target_count;++r)if(setting_targets[r].id==rd32(parent+0x1e4))break;
        if(r==setting_target_count){
            memset(&setting_targets[r],0,sizeof(setting_targets[r]));setting_targets[r].id=rd32(parent+0x1e4);
            /* Only the number between +/- arms this gesture; ZERO/MAX retain normal taps. */
            touch_rect bounds={1,1,0,0,0};setting_targets[r].bounds=bounds;
            ++setting_target_count;
            if(gesture_target_count<256){unsigned i=gesture_target_count++;gesture_targets[i].id=rd32(parent+0x1e4);
                gesture_targets[i].bounds=bounds;gesture_targets[i].flag=1u<<18;gesture_targets[i].active=0;}
        }
        unsigned side=!strcmp(name,"BUTTON_PLUS");
        unsigned w=gesture_worker_count++;gesture_workers[w].id=rd32(node+0x1e4);
        gesture_workers[w].row=r;gesture_workers[w].side=side;gesture_workers[w].seen=0;
    }
    if((gesture_fixes&0x10)&&(!strcmp(name,"HOMELESS_ELEMENT")||!strcmp(name,"GOAL_ENTRIES_SCROLL_PANE"))){flag=1u<<19;active=1;}
    if((gesture_fixes&0x10)&&!strcmp(name,"DANGER_BUTTON")
       &&(law_photo_ancestor(node,"IMPORTANT_DANGER_BUTTONS")||law_photo_ancestor(node,"DANGER_BUTTONS"))
       &&law_photo_ancestor(node,"EXT_SOCIETY_ISSUES_PANEL"))flag=1u<<19;
    if(flag&&gesture_target_count<256){unsigned i=gesture_target_count++;gesture_targets[i].id=rd32(node+0x1e4);
        gesture_targets[i].bounds=gesture_bounds(node);gesture_targets[i].flag=flag;gesture_targets[i].active=active;}
}
static void gesture_touch_hit(uint32_t id,unsigned flags,touch_rect r){
    for(unsigned i=0;i<gesture_worker_count;++i)if(gesture_workers[i].id==id&&!(flags&2)){
        unsigned row=gesture_workers[i].row,side=gesture_workers[i].side;
        gesture_workers[i].seen=1;setting_targets[row].hit[side]=r;
        setting_targets[row].x[side]=(r.left+r.right)*.5f;setting_targets[row].y[side]=(r.top+r.bottom)*.5f;
        if(flags&0x10){setting_targets[row].enabled|=1u<<side;setting_targets[row].swipe_enabled|=1u<<side;}
    }
    for(unsigned i=0;i<gesture_target_count;++i)if(gesture_targets[i].id==id&&gesture_targets[i].flag!=(1u<<18)&&!(flags&2)&&(flags&0x10)){
        gesture_targets[i].bounds=r;gesture_targets[i].active=1;
    }
    for(unsigned i=0;i<gesture_tab_count;++i)if(gesture_tabs[i].id==id){gesture_tabs[i].bounds=r;gesture_tabs[i].active=!(flags&2)&&(flags&0x10);}
}
/* Native HITs include the selection-mask projection absent from parent_transform.
 * Publish the actual gap only after both +/- HIT rectangles have been observed. */
static void gesture_touch_finish(void){
    for(unsigned i=0;i<gesture_worker_count;++i){
        unsigned row=gesture_workers[i].row,seen=0;
        for(unsigned j=0;j<gesture_worker_count;++j)if(gesture_workers[j].row==row&&gesture_workers[j].seen)seen|=1u<<gesture_workers[j].side;
        if(seen!=3)continue;
        touch_rect minus=setting_targets[row].hit[0],plus=setting_targets[row].hit[1];
        touch_rect bounds={minus.right,fminf(minus.top,plus.top),plus.left,fmaxf(minus.bottom,plus.bottom),0};
        if(bounds.left>=bounds.right||bounds.top>=bounds.bottom)continue;
        setting_targets[row].bounds=bounds;
        for(unsigned j=0;j<gesture_target_count;++j)if(gesture_targets[j].id==setting_targets[row].id&&gesture_targets[j].flag==(1u<<18)){
            gesture_targets[j].bounds=bounds;gesture_targets[j].active=1;
        }
    }
}
static unsigned gesture_context(float x,float y){
    unsigned result=(gesture_fixes&4)?1u<<21:0;
    for(unsigned i=0;i<gesture_target_count;++i)if(gesture_targets[i].active&&gesture_contains(gesture_targets[i].bounds,x,y))result|=gesture_targets[i].flag;
    return result;
}
static uint64_t gesture_tab_target(float x,float y,int direction){
    /* Start on a tab: swipe left selects its right neighbour, right selects its left neighbour.
     * Using actual HIT centres avoids any dependency on translated captions or selected-state ABI. */
    if(!(gesture_fixes&2))return 0;
    for(unsigned i=0;i<gesture_tab_count;++i)if(gesture_tabs[i].active&&gesture_contains(gesture_tabs[i].bounds,x,y)){
        touch_rect origin=gesture_tabs[i].bounds;float cx=(origin.left+origin.right)*.5f,best=INFINITY;int target=-1;
        for(unsigned j=0;j<gesture_tab_count;++j)if(gesture_tabs[j].active){touch_rect r=gesture_tabs[j].bounds;
            float dx=(r.left+r.right)*.5f-cx;if(direction==13)dx=-dx;
            if(dx>0&&dx<best){best=dx;target=(int)j;}
        }
        if(target>=0){touch_rect r=gesture_tabs[target].bounds;return touch_point((r.left+r.right)*.5f,(r.top+r.bottom)*.5f);}
        break;
    }
    return 0;
}
