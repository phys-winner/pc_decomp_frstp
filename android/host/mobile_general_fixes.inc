/* Relay g4: local enabled bits projected from mobile_ui_fix.inc.
 * 01 loading spinner; 02 settings labels; 04 save ink; 08 construction; 10 hover.
 * Run after the established recipes so their font metrics and phone transforms are final. */
#include "win64_window.h"
/* The production window adapter provides this; standalone layout fixtures omit USER32. */
extern int win64_window_call(CPU*,const char*) __attribute__((weak));

static unsigned general_fixes_mask(void){
    unsigned enabled=phone_ui_general_enabled();
    atomic_store(&general_fixes_enabled,enabled);
    return enabled;
}

static void general_loading_fix(CPU *cpu){
    if(!loading_hint||rd64(loading_hint)!=GVA(0x141EE06E0)||rd32(loading_hint+0x1e4)!=loading_hint_id)return;
    uint64_t root=rd64(loading_hint+0x230),spinner=root?law_photo_child(root,"SPINNER_NEWER"):0;
    if(!spinner)return;
    mobile_layout *base=remember_layout(spinner);if(!base)return;
    float aspect=frostpunk_display_aspect?frostpunk_display_aspect():16.f/9.f;
    float extra=(general_fixes_mask()&1u)&&fp_port_setting_get(FP_SETTING_UI_SCALE)>100
        ?fmaxf(0,(720.f*aspect-1280.f)*.5f):0;
    layout_position(cpu,spinner,base->x+extra,base->y);
}

/* Keep a column's existing wrap width and metrics. The longest measured line is centred;
 * native wrapping and row height stay owned by the approved text-fit recipes. */
static void general_setting_fix(CPU *cpu,uint64_t node,unsigned enabled){
    mobile_layout *base=remember_layout(node);if(!base)return;
    float ink=rdss(node+0x4d0),width=rdss(node+0x100),shift=0;
    if(enabled&&isfinite(ink)&&ink>0&&ink<width)shift=(width-ink)*.5f*rdss(node+0xf0);
    layout_position(cpu,node,base->x+shift,rdss(node+0xc4));
}

static unsigned general_build_sizing;
static void general_build_size(CPU *cpu,uint64_t node,float width){
    /* Native relayout can reset actual +100 while requested +210 still matches.
     * Repair both, including callbacks after the normal pre-render recipe. */
    if(general_build_sizing||(fabsf(rdss(node+0x210)-width)<=.01f&&fabsf(rdss(node+0x100)-width)<=.01f))return;
    float size[4]={width,rdss(node+0x214),0,0};
    ++general_build_sizing;
    call(cpu,UINT64_C(0x140EC4C70),node,size,0,0,0);
    /* SetSize queues its actual-size update in the game. Finish the current
     * hit-layout immediately with native SetActualSize, preserving invalidation. */
    if(fabsf(rdss(node+0x100)-width)>.01f)call(cpu,UINT64_C(0x140F99FB0),node,size,0,0,0);
    --general_build_sizing;
}

static int general_build_target(uint64_t node,unsigned kind,float *position,float *size){
    float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
    float scale=rdss(node+0xf0),width=rdss(GVA(0x142980E60)),right=screen_canvas_right();
    if(!(sx>0&&scale>0))return 0;
    float left=width-right;
    float edge=kind==1?left+73:kind==2?left+32:right-32;
    *position=(edge-x)/sx-(rdss(node+0xd0)+(kind==3?rdss(node+0x100):0))*scale;
    *size=kind==1?(right-left-146)/(sx*scale):rdss(node+0x210);
    return isfinite(*position)&&isfinite(*size)&&*size>0;
}

static int general_build_position(CPU *cpu,void (*original)(CPU*)){
    uint64_t node=cpu->rcx;unsigned kind=construction_widget(node);
    if(!kind||applied_scale<=100||!(general_fixes_mask()&8u))return 0;
    float x,width;if(!general_build_target(node,kind,&x,&width))return 0;
    remember_layout(node);
    if(kind==1)general_build_size(cpu,node,width);
    /* Hold/tooltip callbacks arrive after general_fixes. Keep their Y/Z/W animation,
     * but never let desktop X overwrite the phone's arrow gutters or pane origin. */
    _Alignas(16) float position[4];uint64_t input=cpu->rdx;
    memcpy(position,(void*)(uintptr_t)input,16);position[0]=x;
    unsigned dock=rd32(node+0x138);wr32(node+0x138,0);cpu->rdx=(uintptr_t)position;
    original(cpu);wr32(node+0x138,dock);if(cpu->rdx==(uintptr_t)position)cpu->rdx=input;
    return 1;
}

static void general_viewport(CPU *cpu,uint64_t node){
    mobile_layout *base=remember_layout(node);if(!base)return;
    float x,width;if(!general_build_target(node,1,&x,&width))return;
    general_build_size(cpu,node,width);
    layout_position(cpu,node,x,base->y);
}

static void general_build_fix(CPU *cpu,uint64_t root,unsigned enabled){
    unsigned budget=1024;
    uint64_t pane=ui_find_named(root,"BUILDING_SCROLL_PANE",0,&budget);
    if(!pane)return;
    mobile_layout *base=remember_layout(pane);if(!base)return;
    float width=rdss(GVA(0x142980E60));
    /* The old left arrow HIT (x309..420) lay inside Tent (x292..573).
     * Reserve its 37-unit clip plus a four-unit gap at BOTH ends of the viewport. */
    if(enabled)general_viewport(cpu,pane);
    /* prepare_canvas recomputes the legacy pane and arrow geometry every pass.
     * Keep that live baseline when disabled, rather than replaying a cached phone
     * layout at 100%. Tabs still need position restoration below. */
    const char *names[2]={"left_button_clip","right_button_clip"};
    for(unsigned i=0;i<2;++i){
        budget=1024;uint64_t arrow=ui_find_named(root,names[i],0,&budget);
        mobile_layout *ab=arrow?remember_layout(arrow):NULL;if(!ab)continue;
        float x,w;
        if(enabled&&general_build_target(arrow,i+2,&x,&w))layout_position(cpu,arrow,x,ab->y);
    }
    budget=1024;uint64_t tabs=ui_find_named(root,"BUILDING_TABS_PANEL",0,&budget);
    mobile_layout *tb=tabs?remember_layout(tabs):NULL;
    if(tb){
        float l=INFINITY,r=-INFINITY;unsigned count=0;
        for(uint64_t child=rd64(tabs+0x220);child&&count++<32;child=rd64(child+0x240)){
            if(!(rd32(child+0x1e0)&0x10)||(rd32(child+0x1e0)&2))continue;
            float a=rdss(child+0xf0),cx=rdss(child+0xc0)+rdss(child+0xd0)*a;
            l=fminf(l,cx);r=fmaxf(r,cx+rdss(child+0x100)*a);
        }
        float x,y,sx,sy;parent_transform(tabs,&x,&y,&sx,&sy);
        if(sx>0&&r>l)layout_position(cpu,tabs,enabled?(width*.5f-x)/sx-(l+r)*.5f*rdss(tabs+0xf0):tb->x,tb->y);
    }
}

static uint64_t general_selection;
static uint32_t general_selection_id;
static unsigned general_selection_pending,general_selection_seen;
static unsigned general_q26_last_probe,general_q26_probe_wait,general_q26_sequence,general_q26_injected;
static void general_fixes_walk(CPU *cpu,uint64_t node,unsigned depth,unsigned mask,unsigned *budget){
    if(!node||depth>36||!*budget||(rd32(node+0x1e0)&2))return;
    --*budget;const char *name=law_photo_name(node);
    if(name){
        if(!strcmp(name,"EXT_TECHNOLOGY_PANEL")&&ui_panel_closed(node))return;
        if(!strcmp(name,"SETTING_SLOT_TEXT")&&rd64(node)==GVA(0x141DED7D8)
           &&law_photo_ancestor(node,"EXT_INGAME_MENU_SETTINGS_PANEL"))
            general_setting_fix(cpu,node,(mask&2u)&&fp_port_setting_get(FP_SETTING_UI_SCALE)>100);
        if(!strcmp(name,"EXT_CONSTRUCTION_PANEL"))general_build_fix(cpu,node,(mask&8u)&&applied_scale>100);
        if(!strcmp(name,"EXT_SELECTION_PANEL")&&ui_shown_chain(node)){
            general_selection_seen=1;
            uint32_t id=rd32(node+0x1e4);
            if(node!=general_selection||id!=general_selection_id){
                general_selection=node;general_selection_id=id;general_selection_pending=1;general_q26_probe_wait=0;general_q26_injected=0;
            }
        }
    }
    unsigned count=0;
    for(uint64_t child=rd64(node+0x220);child&&count++<1024;child=rd64(child+0x240))
        general_fixes_walk(cpu,child,depth+1,mask,budget);
}

/* Optional one-shot diagnostic fault injection, deliberately separate from normal
 * suppression. A new nonzero decimal token arms the next opening; empty = no probe. */
static unsigned general_q26_probe_request(void){
#ifdef __ANDROID__
    char value[PROP_VALUE_MAX]={0};__system_property_get("debug.fp.q26_probe",value);
    return (unsigned)strtoul(value,NULL,10);
#else
    const char *value=getenv("debug.fp.q26_probe");return value?(unsigned)strtoul(value,NULL,10):0;
#endif
}

static uint64_t general_q26_button(uint64_t node,unsigned depth,unsigned *budget){
    if(!node||depth>28||!*budget||(rd32(node+0x1e0)&2))return 0;
    --*budget;const char *name=law_photo_name(node);
    if(name&&!strcmp(name,"DECONSTRUCT_BUTTON")&&(rd32(node+0x1e0)&0x10)&&ui_shown_chain(node))return node;
    unsigned count=0;
    for(uint64_t child=rd64(node+0x220);child&&count++<1024;child=rd64(child+0x240)){
        uint64_t found=general_q26_button(child,depth+1,budget);if(found)return found;
    }
    return 0;
}

static unsigned general_q26_hit(uint64_t button,touch_rect *bounds){
    if(!button)return 0;
    uint64_t owner=ui_owner_screen(button),rects=owner?rd64(owner+0x2f0):0;
    unsigned count=owner?rd32(owner+0x2f8):0,id=rd32(button+0x1e4);
    if(!rects||count>20000)return 0;
    for(unsigned i=0;i<count;++i){
        uint64_t at=rects+(uint64_t)i*0x50;unsigned flags=rd32(at+0x44);
        if(rd32(at+0x40)!=id||(flags&2)||!(flags&0x10))continue;
        touch_rect r={1,1,0,0,0};
        for(unsigned v=0;v<4;++v){float x=(rdss(at+v*16)+1)*.5f,y=(1-rdss(at+v*16+4))*.5f;
            r.left=fminf(r.left,x);r.right=fmaxf(r.right,x);r.top=fminf(r.top,y);r.bottom=fmaxf(r.bottom,y);}
        if(r.left>=0&&r.top>=0&&r.right<=1&&r.bottom<=1&&r.left<r.right&&r.top<r.bottom){*bounds=r;return 1;}
    }
    return 0;
}

static unsigned general_q26_cursor(CPU *cpu,int32_t point[2],int32_t client[4]){
    CPU c=*cpu;c.rcx=(uintptr_t)point;win64_window_call(&c,"GetCursorPos");if(!c.rax)return 0;
    c=*cpu;win64_window_call(&c,"GetForegroundWindow");uint64_t window=c.rax;if(!window)return 0;
    c=*cpu;c.rcx=window;c.rdx=(uintptr_t)client;win64_window_call(&c,"GetClientRect");
    return c.rax&&client[0]==0&&client[1]==0&&client[2]>0&&client[3]>0;
}

static void general_fixes(CPU *cpu,uint64_t screen){
    unsigned budget=50000,mask=general_fixes_mask();general_selection_seen=0;
    general_fixes_walk(cpu,screen,0,mask,&budget);
    /* A UIScreen can also be the loading/menu screen. Only the gameplay FRAME owns selection. */
    uint64_t frame=law_photo_child(screen,"FRAME");
    if(frame&&law_photo_child(frame,"HUD")&&!general_selection_seen){
        general_selection=0;general_selection_id=0;general_selection_pending=0;
    }
    if(!general_selection_pending)return;
    unsigned request=general_q26_probe_request(),probe=request&&request!=general_q26_last_probe;
    if(!(mask&0x10u)&&!probe){general_selection_pending=0;return;}
    if(!atomic_load(&touch_construction)||!win64_window_call)return;
    CPU c=*cpu;c.rcx=1;win64_window_call(&c,"GetAsyncKeyState");
    if(c.rax&0x8000u)return; /* Never move a pressed pointer or interfere with click acknowledgement. */
    unsigned target_budget=4096;uint64_t button=general_q26_button(general_selection,0,&target_budget);
    touch_rect hit={0};unsigned target=general_q26_hit(button,&hit);
    int32_t point[2]={0},client[4]={0};unsigned cursor=general_q26_cursor(cpu,point,client),injected=0;
    if(probe){
        /* Give the new screen's native HIT registry time to publish its control.
         * No click or command is injected, including with suppression disabled. */
        if((!target||!cursor)&&++general_q26_probe_wait<16)return;
        general_q26_last_probe=request;
        if(target&&cursor){
            int32_t px=(int32_t)((hit.left+hit.right)*.5f*client[2]),py=(int32_t)((hit.top+hit.bottom)*.5f*client[3]);
            c=*cpu;c.rcx=(uint32_t)px;c.rdx=(uint32_t)py;win64_window_call(&c,"SetCursorPos");
            if(c.rax){point[0]=px;point[1]=py;injected=general_q26_injected=1;}
        }
        fprintf(stderr,"FP_UI_Q26_PROBE request=%u selection_id=%u deconstruct_id=%u hit_norm=%.5f,%.5f,%.5f,%.5f client=%d,%d target_client=%d,%d injected=%u suppress_enabled=%u\n",
            request,general_selection_id,button?rd32(button+0x1e4):0,hit.left,hit.top,hit.right,hit.bottom,client[2],client[3],point[0],point[1],injected,(mask&0x10u)!=0);
    }
    if(!(mask&0x10u)){general_selection_pending=0;return;}
    int inside=-1;
    if(target&&cursor){float x=(float)point[0]/client[2],y=(float)point[1]/client[3];
        inside=x>=hit.left&&x<=hit.right&&y>=hit.top&&y<=hit.bottom;}
    /* Park in the left margin, clear of the card and the edge-scroll zone.
     * The engine interprets (0,0) as a continuous diagonal pan (141A02A60). */
    if(!cursor||client[2]<16||client[3]<2)return;
    int32_t x=client[2]/16,y=client[3]/2;
    c=*cpu;c.rcx=x;c.rdx=y;win64_window_call(&c,"SetCursorPos");
    if(c.rax){
        general_selection_pending=0; /* One real guest hover move, outside the new card. */
        fprintf(stderr,"FP_UI_Q26_SUPPRESS seq=%u selection_id=%u old_client=%d,%d client=%d,%d deconstruct_id=%u hit_norm=%.5f,%.5f,%.5f,%.5f inside=%d probe=%u parked=%d,%d\n",
            ++general_q26_sequence,general_selection_id,point[0],point[1],client[2],client[3],button?rd32(button+0x1e4):0,hit.left,hit.top,hit.right,hit.bottom,inside,general_q26_injected,x,y);
    }
}

/* Save's background art is about 216 physical pixels left of its content centre at 200%.
 * Move only the leaf background mask draw/camera, never text masks or input children.
 * dialog_mask_render still owns perspective/viewport compensation. */
static void (*general_mask_original)(CPU*);
static float general_mask_shift;
static void general_mask_draw(CPU *cpu){
    uint64_t input=cpu->rdx;if(!input){general_mask_original(cpu);return;}
    float matrix[16];memcpy(matrix,(void*)(uintptr_t)input,sizeof(matrix));
    matrix[12]+=general_mask_shift;cpu->rdx=(uintptr_t)matrix;
    general_mask_original(cpu);if(cpu->rdx==(uintptr_t)matrix)cpu->rdx=input;
}
static int general_save_mask(CPU *cpu,void (*original)(CPU*)){
    uint64_t node=cpu->rcx;const char *name=law_photo_name(node);
    if(!(general_fixes_mask()&4u)||fp_port_setting_get(FP_SETTING_UI_SCALE)<=100
       ||!name||strcmp(name,"SFX_MASK")||rd64(node+0x220)
       ||!law_photo_ancestor(node,"EXT_INGAME_MENU_SAVEGAME_PANEL"))return 0;
    float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
    general_mask_shift=96.f*sx*rdss(node+0xf0);general_mask_original=original;
    if(!dialog_mask_render(cpu,general_mask_draw))general_mask_draw(cpu);
    return 1;
}
