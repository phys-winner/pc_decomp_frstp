/* Game-thread snapshot only. JNI queries never dereference guest UI objects.
 * This is deliberately separate from pointer/context: it cannot acquire drags,
 * scrolls, holds, pinch gestures or synthetic construction clicks. */
typedef struct { uint64_t screen,panel; uint32_t id; touch_rect region,rect; float quad[8]; unsigned eligible,guard,priority,construction; } phone_tap_hit_t;
static phone_tap_hit_t phone_taps[4096];
static unsigned phone_tap_count,phone_tap_overflow,phone_tap_enabled,phone_tap_log;
static unsigned phone_tap_modal_priority;
static uint64_t phone_tap_epoch;
static struct { uint64_t point,screen; uint32_t id; } phone_tap_frozen;
static struct { uint64_t screen; uint32_t id; uint64_t panel; touch_rect region,control; unsigned eligible,priority,construction,region_only; } phone_tap_controls[2048];
static struct {uint64_t screen,panel;touch_rect rect;} phone_tap_native_regions[8];
static unsigned phone_tap_native_region_count;
static unsigned phone_tap_control_count;
static ui_index_slot phone_tap_index[4096];
__attribute__((weak)) float frostpunk_display_aspect(void);
static int phone_tap_inside(touch_rect r,float x,float y){return x>=r.left&&x<=r.right&&y>=r.top&&y<=r.bottom;}
static int phone_tap_quad(const phone_tap_hit_t *h,float x,float y){
    /* Native EC8050 tests triangles (0,1,2) and (0,2,3): perimeter order. */
    const unsigned order[4]={0,1,2,3};float positive=0,negative=0;
    for(unsigned i=0;i<4;++i){unsigned a=order[i],b=order[(i+1)&3];
        float cross=(h->quad[b*2]-h->quad[a*2])*(y-h->quad[a*2+1])-(h->quad[b*2+1]-h->quad[a*2+1])*(x-h->quad[a*2]);
        if(cross>0.0000001f)positive=1;if(cross<-.0000001f)negative=1;
    }
    return !(positive&&negative);
}
static int phone_tap_region(uint64_t node,touch_rect *r){
    float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
    float a=rdss(node+0xf0),b=rdss(node+0xf4),w=rdss(GVA(0x142980E60)),h=rdss(GVA(0x142980E64));
    if(w<=0||h<=0||!isfinite(sx*a)||!isfinite(sy*b)||fabsf(sx*a)<.000001f||fabsf(sy*b)<.000001f)return 0;
    float l=x+sx*(rdss(node+0xc0)+rdss(node+0xd0)*a),t=y+sy*(rdss(node+0xc4)+rdss(node+0xd4)*b);
    float right=l+rdss(node+0x100)*sx*a,bottom=t+rdss(node+0x104)*sy*b;
    /* Right slider ends mirror the native left-arrow geometry with scale X<0. */
    *r=(touch_rect){fminf(l,right)/w,fminf(t,bottom)/h,fmaxf(l,right)/w,fmaxf(t,bottom)/h,0};
    return r->left<r->right&&r->top<r->bottom;
}
static touch_rect phone_tap_map_region(touch_rect panel,touch_rect control,touch_rect hit){
    /* Anchor the owner's relative bounds to the authoritative native HIT.
     * This carries wide-view projection and native docking translations which
     * are absent from parent_transform's authored layout coordinates. */
    float sx=(hit.right-hit.left)/(control.right-control.left),sy=(hit.bottom-hit.top)/(control.bottom-control.top);
    return (touch_rect){hit.left+(panel.left-control.left)*sx,hit.top+(panel.top-control.top)*sy,
        hit.right+(panel.right-control.right)*sx,hit.bottom+(panel.bottom-control.bottom)*sy,0};
}
static int phone_tap_panel(const char *n){
    /* Proven UI owners only: never a full-screen world/map hit surface. */
    return n&&(!strcmp(n,"EXT_TIME_PANEL")||!strcmp(n,"EXT_SELECTION_PANEL")
        ||!strcmp(n,"EXT_CONSTRUCTION_PANEL")||!strcmp(n,"EXT_PHOTO_MODE_PANEL")
        ||!strcmp(n,"EXT_DILEMMA_PANEL")||!strncmp(n,"EXT_DILEMMA_",12)
        ||!strcmp(n,"EXT_ECONOMY_PANEL")||!strcmp(n,"EXT_INGAME_MENU_SETTINGS_PANEL")
        ||!strcmp(n,"EXT_SETTINGS_PANEL")||!strcmp(n,"EXT_OPTIONS_PANEL"));
}
static unsigned phone_tap_action(const char *name,const char *parent){
    return strstr(name,"BUTTON")!=NULL||!strncmp(name,"ARROW_",6)||!strcmp(name,"CHOICE")||!strcmp(name,"ABILITY")
        ||(parent&&!strcmp(parent,"BUILDING_TABS_PANEL"));
}
static void phone_tap_reset(void){
    phone_tap_count=phone_tap_control_count=phone_tap_overflow=phone_tap_modal_priority=phone_tap_native_region_count=0;
    memset(phone_tap_index,0,sizeof(phone_tap_index));phone_tap_epoch=monotonic_ns();
    phone_tap_enabled=fp_port_setting_get(FP_SETTING_UI_SCALE)>=200&&phone_ui_fix(PHONE_TAP_SNAP);
#ifdef __ANDROID__
    static uint64_t checked;
    if(phone_tap_epoch-checked>500000000u){char value[PROP_VALUE_MAX]={0};__system_property_get("debug.fp.tap_snap",value);phone_tap_log=atoi(value)!=0;checked=phone_tap_epoch;}
#endif
}
static void phone_tap_control(uint64_t control,const char *name){
    if(!phone_tap_enabled||!name||!(rd32(control+0x1e0)&0x10)||!ui_shown_chain(control))return;
    /* A modal's screen-sized dismissal backdrop is panel ownership, not a
     * small control whose exact area should defeat nearby choice targets. */
    if(!strcmp(name,"BUTTON_HIDE")||!strcmp(name,"HIDE_BLOCKER")||!strcmp(name,"MODAL_GUARD")||strstr(name,"SPACER"))return;
    /* Input-enabled containers and scroll panes are exact-hit guards, not snap destinations. */
    uint64_t parent=rd64(control+0x230);
    const char *parent_name=parent?(const char*)(uintptr_t)rd64(parent+0x1d8):NULL;
    unsigned button=phone_tap_action(name,parent_name);
    unsigned region_only=!strcmp(name,"SCROLLABLE_CONTAINER")||!strcmp(name,"BLOCK_EVENTS");
    if(!button&&rd64(control)!=GVA(0x141D79F78)&&strcmp(name,"TOGGLE_ELEMENT")
        &&strcmp(name,"DRAG_ELEMENT")&&rd64(control)!=GVA(0x141DAC248)&&!region_only)return;
    uint64_t panel=rd64(control+0x230);
    for(unsigned depth=0;panel&&depth<40;++depth,panel=rd64(panel+0x230)){
        const char *n=(const char*)(uintptr_t)rd64(panel+0x1d8);
        if(phone_tap_panel(n))break;
    }
    touch_rect region={1,1,0,0},raw={1,1,0,0};
    unsigned eligible=button&&panel&&phone_tap_region(panel,&region)&&phone_tap_region(control,&raw);
    if(eligible)for(uint64_t a=rd64(control+0x230);a&&a!=panel;a=rd64(a+0x230)){
        if(rd64(a)==GVA(0x141DA74C8)){touch_rect clip;
            if(phone_tap_region(a,&clip)){region.left=fmaxf(region.left,clip.left);region.top=fmaxf(region.top,clip.top);
                region.right=fminf(region.right,clip.right);region.bottom=fminf(region.bottom,clip.bottom);}}
    }
    const char *owner=panel?(const char*)(uintptr_t)rd64(panel+0x1d8):NULL;
    unsigned construction=owner&&!strcmp(owner,"EXT_CONSTRUCTION_PANEL");
    if(region_only&&!construction)return;
    unsigned priority=owner&&strstr(owner,"DILEMMA")?3:owner&&(strstr(owner,"SETTINGS")||strstr(owner,"OPTIONS")
        ||strstr(owner,"PHOTO_MODE")||!strcmp(owner,"EXT_ECONOMY_PANEL"))?2:0;
    if(eligible&&priority>phone_tap_modal_priority)phone_tap_modal_priority=priority;
    if(phone_tap_control_count==2048){phone_tap_overflow=1;return;}
    unsigned i=phone_tap_control_count++;
    uint64_t screen=ui_owner_screen(control);uint32_t id=rd32(control+0x1e4);
    phone_tap_controls[i].screen=screen;phone_tap_controls[i].id=id;
    phone_tap_controls[i].panel=panel;phone_tap_controls[i].region=region;
    phone_tap_controls[i].control=raw;
    phone_tap_controls[i].eligible=eligible;
    phone_tap_controls[i].priority=priority;
    phone_tap_controls[i].construction=construction;phone_tap_controls[i].region_only=region_only;
    ui_index_add(phone_tap_index,4095,screen,id,(int)i);
}
static void phone_tap_hit(uint64_t screen,uint32_t id,unsigned flags,touch_rect r,uint64_t at){
    if(!phone_tap_enabled||(flags&2)||!(flags&0x10)||r.left>=r.right||r.top>=r.bottom)return;
    if(phone_tap_count==4096){phone_tap_overflow=1;return;}
    phone_tap_hit_t *h=&phone_taps[phone_tap_count++];
    *h=(phone_tap_hit_t){.screen=screen,.id=id,.rect=r};
    for(unsigned v=0;v<4;++v){h->quad[v*2]=(rdss(at+v*16)+1)*.5f;h->quad[v*2+1]=(1-rdss(at+v*16+4))*.5f;}
    int i=ui_index_find(phone_tap_index,4095,screen,id);
    if(i>=0){h->guard=!phone_tap_controls[i].region_only;h->eligible=phone_tap_controls[i].eligible;h->panel=phone_tap_controls[i].panel;h->priority=phone_tap_controls[i].priority;
        h->construction=phone_tap_controls[i].construction;
        if(phone_tap_controls[i].region_only){h->eligible=0;
            if(phone_tap_native_region_count<8){unsigned k=phone_tap_native_region_count++;
                phone_tap_native_regions[k].screen=screen;phone_tap_native_regions[k].panel=h->panel;phone_tap_native_regions[k].rect=r;}
            else phone_tap_overflow=1;
        }
        if(h->eligible){touch_rect raw=phone_tap_controls[i].control;
            h->region=phone_tap_map_region(phone_tap_controls[i].region,raw,r);
            /* A native viewport can leave only a sliver of a scrolled button.
             * Keep that exact hit, but do not expand a partially clipped target. */
            float aspect=frostpunk_display_aspect?frostpunk_display_aspect():0;
            if(aspect>0){float expected=rdss(GVA(0x142980E60))/rdss(GVA(0x142980E64))/aspect;
                float ratio=((r.right-r.left)/(raw.right-raw.left))/((r.bottom-r.top)/(raw.bottom-raw.top));
                if(!isfinite(ratio)||fabsf(ratio/expected-1)>.15f)h->eligible=0;}
        }}
}
/* Called ONLY from the confirmed ACTION_UP single tap branch. Width and height
 * are Java view pixels, independent of render resolution and menu canvas scale. */
__attribute__((visibility("default"))) uint64_t frostpunk_mobile_tap_target(float x,float y,int width,int height){
    touch_activity();
    if(!isfinite(x)||!isfinite(y)||x<0||x>1||y<0||y>1||width<=0||height<=0)return 0;
    pthread_mutex_lock(&input_mutex);
    phone_tap_frozen.point=0;
    if(!phone_tap_enabled||phone_tap_overflow||painter_kind||monotonic_ns()-phone_tap_epoch>250000000u){
        pthread_mutex_unlock(&input_mutex);return frostpunk_mobile_swipe_target(x,y,2);
    }
    /* Never steal ANY native interactive exact hit, including unclassified inputs. */
    for(unsigned i=0;i<phone_tap_count;++i)if(phone_taps[i].guard&&phone_taps[i].priority>=phone_tap_modal_priority
        &&phone_tap_inside(phone_taps[i].rect,x,y)&&phone_tap_quad(&phone_taps[i],x,y)){
        pthread_mutex_unlock(&input_mutex);
        /* Preserve notification collapse and photo/law special tap semantics. */
        return frostpunk_mobile_swipe_target(x,y,2);
    }
    int best=-1;float distance=INFINITY,centre=INFINITY;unsigned best_grown=0;
    for(unsigned i=0;i<phone_tap_count;++i){phone_tap_hit_t *h=&phone_taps[i];touch_rect r=h->rect;
        unsigned inside=phone_tap_inside(h->region,x,y);
        if(h->construction){inside=0;
            /* Construction docking is applied in the native render transform.
             * Its authored root is not its screen bounds. These native input
             * containers prove UI ownership without expanding into city ground. */
            for(unsigned k=0;k<phone_tap_native_region_count;++k)
                if(phone_tap_native_regions[k].screen==h->screen&&phone_tap_native_regions[k].panel==h->panel
                    &&phone_tap_inside(phone_tap_native_regions[k].rect,x,y)){inside=1;break;}}
        if(!h->eligible||h->priority<phone_tap_modal_priority||!inside)continue;
        float dx=fmaxf(fmaxf(r.left-x,x-r.right),0)*width,dy=fmaxf(fmaxf(r.top-y,y-r.bottom),0)*height;
        float d=hypotf(dx,dy),c=hypotf((x-(r.left+r.right)*.5f)*width,(y-(r.top+r.bottom)*.5f)*height);
        if(d>45)continue;
        float cx=(r.left+r.right)*.5f,cy=(r.top+r.bottom)*.5f;
        unsigned grown=fabsf(x-cx)*width<=fmaxf(90,(r.right-r.left)*width)*.5f
            &&fabsf(y-cy)*height<=fmaxf(90,(r.bottom-r.top)*height)*.5f;
        /* Within overlapping 90px effective targets the nearest centre owns
         * contested space. Outside those targets use nearest edge, then centre. */
        if(best<0||(grown&&!best_grown)||(grown==best_grown&&(grown?c<centre:
            d<distance-.001f||(fabsf(d-distance)<=.001f&&c<centre)))){
            best=(int)i;distance=d;centre=c;best_grown=grown;
        }
    }
    uint64_t result=0;
    if(best>=0){phone_tap_hit_t *h=&phone_taps[best];float tx=(h->rect.left+h->rect.right)*.5f,ty=(h->rect.top+h->rect.bottom)*.5f;
        result=touch_point(tx,ty);
        phone_tap_frozen.point=result;phone_tap_frozen.screen=h->screen;phone_tap_frozen.id=h->id;
        if(phone_tap_log)fprintf(stderr,"FP_TAP_SNAP from=%.1f,%.1f to=%.1f,%.1f id=%u distance=%.2f\n",x*width,y*height,tx*width,ty*height,h->id,distance);
    }
    pthread_mutex_unlock(&input_mutex);
    return result?result:frostpunk_mobile_swipe_target(x,y,2);
}
__attribute__((visibility("default"))) int frostpunk_mobile_tap_valid(float x,float y){
    pthread_mutex_lock(&input_mutex);
    /* Legacy tap targets retain their existing handling. Snapped taps must
     * still refer to the same eligible native ID before injecting Down. */
    uint32_t bits[2]={(uint32_t)(phone_tap_frozen.point>>32),(uint32_t)phone_tap_frozen.point};float frozen[2];memcpy(frozen,bits,8);
    int valid=!phone_tap_frozen.point||fabsf(x-frozen[0])>0.000001f||fabsf(y-frozen[1])>0.000001f;
    if(!valid&&phone_tap_enabled&&monotonic_ns()-phone_tap_epoch<=250000000u)
        for(unsigned i=0;i<phone_tap_count;++i){phone_tap_hit_t *h=&phone_taps[i];
            if(h->eligible&&h->priority>=phone_tap_modal_priority&&h->screen==phone_tap_frozen.screen&&h->id==phone_tap_frozen.id
                &&phone_tap_inside(h->rect,x,y)&&phone_tap_quad(h,x,y)){valid=1;break;}}
    pthread_mutex_unlock(&input_mutex);return valid;
}
