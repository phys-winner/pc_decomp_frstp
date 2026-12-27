/* Relay-1128 g1: phone law/photo/technology layouts. All coordinates are canvas units.
 * Bits in debug.fp.ui_fix DISABLE Q8/Q14/Q21/Q24 respectively. */
/* The fit of phone_fix_text: what it was asked for (slot width, height cap, first scale), what it left in the widget
 * (font, wrap, wrap height, ink, measured height, requested size, UI scale, canvas; string, line limit) and its result.
 * same counts the passes that ended with this very state. */
typedef struct {float asked[3],left[10];uint64_t string;unsigned limit,same;float scale,height;} phone_text_fit_saved;
typedef struct {uint64_t node,bit;uint32_t id;unsigned active,flags,owned_flags,picture_saved,placement_only;float picture[32],color[4],transition;
    uint64_t order_parent,order_before;uint32_t order_parent_id,order_before_id;
    unsigned pin_pass,pin_bits,pin_limit;float pin_pos[2],pin_scale[2],pin_size[2],pin_font,pin_wrap[2],pin_center[2];phone_text_fit_saved fit;} phone_fix_saved;
/* Final geometry pin (12-02): recipes run in fp_mobile_ui_before, then native EC7240 may rewrite the same
 * nodes (progress refresh, flows, tab animations), and that frame is drawn: tech names, tab labels and the
 * cost "30" alternated between two states. Every place/box records the node's final local geometry for this
 * UI pass; phone_fix_reassert (fp_mobile_ui_after) restores it with the direct setters. debug.fp.fix_pin=0
 * disables. Text (12-02 cam10): the native entry refresh also resets UIText font size/wrap, so the glyph ink
 * width changes and centred names slide sideways or lose line 2. phone_fix_snapshot_text (end of
 * fp_mobile_ui_before) records +0x3a0 font, +0x37c/+0x380 wrap, +0x384 line limit of every UIText pinned
 * this pass; the reassert rebuilds glyphs with Begin/EndUpdate only when they drifted. */
static unsigned phone_fix_pass=1,phone_fix_text_repairs,phone_fix_layouts; /* layouts: texts our recipes laid out */
static phone_layout_registry phone_fix_registry;
/* At the start of a pass, once in 256 additions. As in the widget tables only a deleted widget loses its entry: the
 * engine takes living ones off the screen and puts them back later (the cards of the social comments, 141A55730), and
 * noted again their phone geometry would become the authored one. Surviving entries keep their page and slot. */
static void phone_layout_collect(void){
    phone_layout_registry *registries[]={&law_photo_registry,&phone_fix_registry};
    for(unsigned n=0;n<2;++n){phone_layout_registry *r=registries[n];
        if(r->added<256)continue;
        for(unsigned i=0;i<r->slots;++i)if(ui_table_gone(r->identities[i].handle))memset(&r->identities[i],0,sizeof(*r->identities));
        memset(r->index,0,r->capacity*sizeof(*r->index));r->count=0;r->next_free=0;r->added=0;
        for(unsigned i=0;i<r->slots;++i)if(r->identities[i].node){
            ui_index_add(r->index,r->capacity-1,r->identities[i].node,r->identities[i].id,(int)i);++r->count;
        }
    }
}
/* Host fixture observation; no guest pointer access or mutation. */
unsigned fp_mobile_layout_registry_count(unsigned which){return which?phone_fix_registry.count:law_photo_registry.count;}
unsigned fp_mobile_layout_registry_slots(unsigned which){return which?phone_fix_registry.slots:law_photo_registry.slots;}
/* Native InsertBefore updates both the logical sibling list and the queued
 * renderer graph; manually changing only +220/+240 leaves painter order stale. */
static void phone_photo_insert(CPU *cpu,uint64_t parent,uint64_t node,uint64_t before){
    CPU c=*cpu;c.rsp=(c.rsp-512)&~UINT64_C(15);win64_pointer(c.rsp-8,256,1);
    c.rcx=parent;c.rdx=node;c.r8=before;c.r9=0;
    push64(&c,UINT64_C(0xe5ee0010));dispatch(&c,UINT64_C(0x140EC0290));
}
/* Validate saved graph handles through the live subtree, without dereferencing
 * an old parent/sibling pointer which may have been freed by a native rebuild. */
static uint64_t phone_photo_live(uint64_t root,uint64_t wanted,uint32_t id,unsigned depth,unsigned *budget){
    if(!root||depth>32||!*budget)return 0;--*budget;
    if(root==wanted&&rd32(root+0x1e4)==id)return root;
    unsigned count=0;for(uint64_t c=rd64(root+0x220);c&&count++<512;c=rd64(c+0x240)){
        uint64_t found=phone_photo_live(c,wanted,id,depth+1,budget);if(found)return found;
    }
    return 0;
}
static unsigned phone_fix_mark(uint64_t node,uint64_t bit){
    if(!law_photo_remember(node))return 0;
    uint32_t id=rd32(node+0x1e4);
    phone_fix_saved *saved=phone_layout_find(&phone_fix_registry,node,id,sizeof(*saved));
    if(!saved){
        saved=phone_layout_add(&phone_fix_registry,node,id,sizeof(*saved));if(!saved)return 0;
        *saved=(phone_fix_saved){.node=node,.id=id,.bit=bit,.flags=rd32(node+0x1e0)};
    }
    saved->active=1;return 1;
}
static void phone_fix_restore(CPU *cpu,uint64_t node){
    phone_fix_saved *saved=phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(*saved));
    if(!saved||!saved->active)return;
    if(applied_scale>100&&phone_ui_fix(saved->bit))return;
    if(saved->order_parent){
        uint64_t root=law_photo_ancestor(node,"SETTINGS_DETAILED");unsigned budget=4096;
        uint64_t parent=phone_photo_live(root,saved->order_parent,saved->order_parent_id,0,&budget);
        budget=4096;uint64_t before=phone_photo_live(root,saved->order_before,saved->order_before_id,0,&budget);
        if(before&&rd64(before+0x230)!=parent)before=0;
        if(parent&&rd64(node+0x230)!=parent)phone_photo_insert(cpu,parent,node,before);
    }
    if(saved->picture_saved){
        memcpy((void*)(uintptr_t)(node+0x2a0),saved->picture,sizeof(saved->picture));
        memcpy((void*)(uintptr_t)(node+0x120),saved->color,sizeof(saved->color));wrss(node+0x340,saved->transition);
    }
    unsigned current=rd32(node+0x1e0)&saved->owned_flags,wanted=saved->flags&saved->owned_flags;
    if(wanted&~current)call_value(cpu,UINT64_C(0x140EC0F60),node,wanted&~current);
    if(current&~wanted)call_value(cpu,UINT64_C(0x140EBE470),node,current&~wanted);
    if(saved->placement_only){
        law_photo_saved *base=phone_layout_find(&law_photo_registry,node,saved->id,sizeof(*base));
        if(base&&base->active){
            unsigned changed=0;
            if(rdss(node+0xc0)==saved->pin_pos[0]&&rdss(node+0xc4)==saved->pin_pos[1]){
                wrss(node+0xc0,base->base.x);wrss(node+0xc4,base->base.y);changed=1;
            }
            if(rdss(node+0xf0)==saved->pin_scale[0]&&rdss(node+0xf4)==saved->pin_scale[1]){
                wrss(node+0xf0,base->base.sx);wrss(node+0xf4,base->base.sy);changed=1;
            }
            if(changed)call_value(cpu,UINT64_C(0x140F95A20),node,0);
            base->active=0;
        }
    } else {
        law_photo_restore(cpu,node);if(rd64(node)==GVA(0x141DA74C8))technology_restore(cpu,node);
    }
    saved->active=0;
}
static void phone_fix_flags(CPU *cpu,uint64_t node,uint64_t bit,unsigned mask,unsigned wanted){
    if(!phone_fix_mark(node,bit))return;
    phone_fix_saved *saved=phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(*saved));
    saved->owned_flags|=mask;
    unsigned current=rd32(node+0x1e0)&mask;wanted&=mask;
    if(wanted&~current)call_value(cpu,UINT64_C(0x140EC0F60),node,wanted&~current);
    if(current&~wanted)call_value(cpu,UINT64_C(0x140EBE470),node,current&~wanted);
}
/* photomode_darken is an alpha gradient, not a black rectangle. Sample its
 * opaque corner (verified in the named gradient's Switch A8 copy),
 * retain the native sprite/material and its parent show/hide animation. */
static void phone_photo_backing(uint64_t node){
    if(rd64(node)!=GVA(0x141DA2AA8)||!phone_fix_mark(node,PHONE_FIX_PHOTO))return;
    phone_fix_saved *saved=phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(*saved));
    if(!saved->picture_saved){
        memcpy(saved->picture,(void*)(uintptr_t)(node+0x2a0),sizeof(saved->picture));
        memcpy(saved->color,(void*)(uintptr_t)(node+0x120),sizeof(saved->color));
        saved->transition=rdss(node+0x340);saved->picture_saved=1;
    }
    for(unsigned i=0;i<4;++i){wrss(node+0x2a0+4*i,.001f);wrss(node+0x2c0+4*i,.001f);}
    for(unsigned i=0;i<16;++i)wrss(node+0x2e0+4*i,1);
    const float black[4]={0,0,0,.94f};memcpy((void*)(uintptr_t)(node+0x120),black,sizeof(black));
    wrss(node+0x340,0);
}
static unsigned phone_fix_pin_enabled(void);
/* Native SetSize (140EC4C70) queues the pivot +0xd0 together with the size: with the layout object at +0x1e8 in
 * mode 0 (+0x134) it is minus half the size. Another thread runs that queue. Two recipes ask for two sizes of a
 * TECH_NAME in every pass (ui_row_text row 1: width + 12, then phone_fix_box), so the live pivot belongs to either
 * one, and a name centred with the other one stood 6 units * scale to the side for a frame. The size requested
 * last (+0x210) is known at once, and its pivot is the one the frame is drawn with. */
static void phone_fix_pivot(uint64_t node,float pivot[2]){
    uint64_t layout=phone_fix_pin_enabled()&16?rd64(node+0x1e8):0;
    unsigned follows=layout&&!rd32(layout+0x134);
    for(unsigned i=0;i<2;++i)pivot[i]=follows?-.5f*rdss(node+0x210+4*i):rdss(node+0xd0+4*i);
}
/* A legacy recipe can queue .55/zero while the getter still reports last frame's
 * .72/.7. A cached setter then skips our correction. Always submit the final g1
 * transform, and finish requested-size changes with native SetActualSize. */
static void phone_fix_place(CPU *cpu,uint64_t node,float left,float top,float scale_x,float scale_y){
    if(!law_photo_remember(node))return;
    unsigned placing=law_photo_placing;law_photo_placing=1;law_photo_unanchor(cpu,node);
    /* Mirror queued unanchoring for this walk's child transforms. The queued
     * commands still execute normally; the original dock/anchors are remembered. */
    wr32(node+0x138,0);wr32(node+0x13c,0);
    float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
    if(sx>0&&sy>0){
        float scale[4]={scale_x/sx,scale_y/sy,0,1};
        call(cpu,UINT64_C(0x140EC46E0),node,scale,0,0,0);
        if(fabsf(rdss(node+0xf0)-scale[0])>.0001f||fabsf(rdss(node+0xf4)-scale[1])>.0001f){
            /* Native opcode 0x13 (140F98324) writes +F0 then invalidates the
             * transform subtree with 140F95A20. Do the same before visiting children. */
            memcpy((void*)(uintptr_t)(node+0xf0),scale,16);
            call_value(cpu,UINT64_C(0x140F95A20),node,0);
        }
        float pivot[2];phone_fix_pivot(node,pivot);
        float position[4]={(left-x)/sx-pivot[0]*scale[0],(top-y)/sy-pivot[1]*scale[1],rdss(node+0xc8),rdss(node+0xcc)};
        call(cpu,UINT64_C(0x140EC3FD0),node,position,0,0,0);
        call(cpu,UINT64_C(0x140F99F00),node,position,0,0,0);
        phone_fix_saved *e=phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(phone_fix_saved));
        if(e&&e->node==node){
            if(e->pin_pass!=phone_fix_pass){e->pin_pass=phone_fix_pass;e->pin_bits=0;}
            e->pin_bits|=1;e->pin_pos[0]=rdss(node+0xc0);e->pin_pos[1]=rdss(node+0xc4);
            e->pin_scale[0]=rdss(node+0xf0);e->pin_scale[1]=rdss(node+0xf4);
        }
    }
    law_photo_placing=placing;
}
static void phone_fix_box(CPU *cpu,uint64_t node,uint64_t bit,float x,float y,float w,float h,float scale){
    if(!node||w<=0||h<=0||scale<=0)return;
    if(!phone_fix_mark(node,bit))return;
    unsigned placing=law_photo_placing;law_photo_placing=1;
    law_photo_unanchor(cpu,node);wr32(node+0x138,0);wr32(node+0x13c,0);
    law_photo_size(cpu,node,w/scale,h/scale);
    if(fabsf(rdss(node+0x100)-w/scale)>.01f||fabsf(rdss(node+0x104)-h/scale)>.01f){
        float size[4]={w/scale,h/scale,0,0};call(cpu,UINT64_C(0x140F99FB0),node,size,0,0,0);
    }
    phone_fix_place(cpu,node,x,y,scale,scale);law_photo_placing=placing;
    phone_fix_saved *e=phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(phone_fix_saved));
    if(e&&e->node==node&&e->pin_pass==phone_fix_pass){
        /* The requested size, not the live one: the queue thread can have set another recipe's size since. */
        e->pin_bits|=2;e->pin_size[0]=w/scale;e->pin_size[1]=h/scale;
    }
}
/* debug.fp.fix_pin: bit 1 geometry, bit 2 text layout, bit 4 re-centre with the final ink, bit 8 legacy
 * technology placement yields to phone-owned nodes, bit 16 pivot of the size requested last (phone_fix_pivot),
 * bit 32 a settled text is not laid out again (phone_fix_text_settled) (default 63; 0 = off).
 * debug.fp.fix_pin_log=1 logs FP_PIN_TEXT lines (node, drifted fields) for up to 400 text repairs, and every
 * 128 passes FP_TEXT_LAYOUTS, the number of texts the recipes have laid out so far. */
static unsigned phone_fix_pin_log,phone_pin_trace,phone_ui_depth;
static unsigned phone_fix_pin_enabled(void){
    static unsigned calls,value=63;
    if(!(calls++&63)){
        value=63;phone_fix_pin_log=0;phone_pin_trace=0;
#ifdef __ANDROID__
        char text[PROP_VALUE_MAX]={0};
        if(__system_property_get("debug.fp.fix_pin",text)>0&&text[0]>='0'&&text[0]<='9')value=(unsigned)atoi(text)&63;
        text[0]=0;
        if(__system_property_get("debug.fp.fix_pin_log",text)>0&&text[0]=='1')phone_fix_pin_log=1;
        text[0]=0;
        if(__system_property_get("debug.fp.pin_trace",text)>0&&text[0]=='1')phone_pin_trace=1;
#endif
    }
    return value;
}
/* cam15 (12-02): technology_contents placed tabs, tab labels, resources etc. with its older .55-era
 * recipe and phone_technology_recipe placed the same node again later in the pass; any native callback in
 * between saw the legacy state (one-frame tab label/frame jumps on flk-cam15). A node the phone recipe has
 * pinned is owned by it: the legacy placement skips it (fix_pin bit 8). */
static unsigned phone_fix_owned(uint64_t node){
    if(!(phone_fix_pin_enabled()&8)||!phone_fix_registry.capacity)return 0;
    phone_fix_saved *e=phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(*e));
    return e&&e->node==node&&e->active&&(e->pin_bits&1)&&phone_ui_fix(e->bit);
}
#define PHONE_FIX_SLOT(r,i) ((phone_fix_saved*)((char*)(r)->pages[(i)/128]+((i)%128)*sizeof(phone_fix_saved)))
/* cam13 trace (debug.fp.pin_trace=1): one pinned TECH_NAME per UI call, up to 12000 lines of
 * FP_PIN_TRACE tag t_us depth pass screen node pin_pass x pin_x ink font. Tags: B = end of
 * fp_mobile_ui_before, H = SetPosition hook (x = requested), A = start of fp_mobile_ui_after,
 * C = centred by the recipe, R = re-centred by phone_fix_snapshot_text. */
static uint64_t phone_pin_trace_node;
#ifdef __ANDROID__
#include <unistd.h>
#define PHONE_TRACE_TID ((int)gettid())
#else
#define PHONE_TRACE_TID 0
#endif
static void phone_pin_trace_log(const char *tag,uint64_t screen,float requested){
    static unsigned lines;
    phone_fix_pin_enabled();
    if(!phone_pin_trace||lines>=12000)return;
    phone_layout_registry *r=&phone_fix_registry;
    phone_fix_saved *e=NULL;
    if(phone_pin_trace_node){
        e=phone_layout_find(r,phone_pin_trace_node,rd32(phone_pin_trace_node+0x1e4),sizeof(*e));
        if(!e||e->node!=phone_pin_trace_node||!e->active||rd64(phone_pin_trace_node)!=GVA(0x141DED7D8)){e=NULL;phone_pin_trace_node=0;}
    }
    for(unsigned i=0;!e&&i<r->slots;++i){
        uint64_t node=r->identities[i].node;if(!node)continue;
        phone_fix_saved *c=PHONE_FIX_SLOT(r,i);
        if(c->node!=node||!c->active||!(c->pin_bits&1)||rd64(node)!=GVA(0x141DED7D8)||rd32(node+0x1e4)!=c->id)continue;
        const char *name=(const char*)(uintptr_t)rd64(node+0x1d8);
        if(name&&!strcmp(name,"TECH_NAME")){e=c;phone_pin_trace_node=node;}
    }
    if(!e)return;
    uint64_t node=phone_pin_trace_node;
    struct timespec now;clock_gettime(CLOCK_MONOTONIC,&now);
    ++lines;
    fprintf(stderr,"FP_PIN_TRACE %s t=%llu tid=%d depth=%u pass=%u screen=%llx node=%llx pin_pass=%u x=%.2f pin_x=%.2f req=%.2f ink=%.2f font=%.2f"
        " pivot=%.2f w=%.2f req_w=%.2f\n",
        tag,(unsigned long long)now.tv_sec*1000000ull+(unsigned long long)now.tv_nsec/1000,PHONE_TRACE_TID,phone_ui_depth,phone_fix_pass,
        (unsigned long long)screen,(unsigned long long)node,e->pin_pass,rdss(node+0xc0),e->pin_pos[0],requested,
        rdss(node+0x4d0),rdss(node+0x3a0),rdss(node+0xd0),rdss(node+0x100),rdss(node+0x210));
}
/* cam13 (12-02): TECH_NAME pins jumped 41 -> 46.6/49.2/58.2 for one pass: phone_fix_center_text read
 * +0x4d0 ink mid-recipe, 11-34 units narrower than the settled 87.45, and centred with it. Centred texts keep
 * their slot in parent-local units (pin_center, pin_bits 8); here, after every recipe, x is recomputed from the
 * final ink, so the frame EC7240 consumes is always centred on the settled glyph layout. */
static void phone_fix_snapshot_text(CPU *cpu){
    phone_layout_registry *r=&phone_fix_registry;
    if(applied_scale<=100||!r->capacity)return;
    unsigned mode=phone_fix_pin_enabled();
    if(phone_fix_pin_log&&!(phone_fix_pass&127))fprintf(stderr,"FP_TEXT_LAYOUTS pass=%u layouts=%u\n",phone_fix_pass,phone_fix_layouts);
    for(unsigned i=0;i<r->slots;++i){
        uint64_t node=r->identities[i].node;if(!node)continue;
        phone_fix_saved *e=PHONE_FIX_SLOT(r,i);
        if(e->node!=node||!e->active||e->pin_pass!=phone_fix_pass||!(e->pin_bits&1))continue;
        if(rd64(node)!=GVA(0x141DED7D8)||rd32(node+0x1e4)!=e->id||rd8(node+0x40e))continue;
        float font=rdss(node+0x3a0),w=rdss(node+0x37c),h=rdss(node+0x380);
        if(!isfinite(font)||font<=0||!isfinite(w)||w<0||!isfinite(h)||h<0)continue;
        e->pin_font=font;e->pin_wrap[0]=w;e->pin_wrap[1]=h;e->pin_limit=rd8(node+0x384);e->pin_bits|=4;
        if(!(mode&4)||!(e->pin_bits&8))continue;
        float ink=rdss(node+0x4d0),f0=rdss(node+0xf0);
        if(!isfinite(ink)||ink<=0||!isfinite(f0)||f0<=0)continue;
        float pivot[2];phone_fix_pivot(node,pivot);
        float target=e->pin_center[0]+fmaxf(0,e->pin_center[1]-ink*f0)*.5f-pivot[0]*f0;
        if(!isfinite(target)||fabsf(target-e->pin_pos[0])<=.01f)continue;
        if(phone_pin_trace&&node==phone_pin_trace_node)
            fprintf(stderr,"FP_PIN_TRACE R pass=%u node=%llx pin_x=%.2f->%.2f ink=%.2f f0=%.4f tid=%d pivot=%.2f w=%.2f req_w=%.2f center=%.2f,%.2f\n",
                phone_fix_pass,(unsigned long long)node,e->pin_pos[0],target,ink,f0,PHONE_TRACE_TID,rdss(node+0xd0),rdss(node+0x100),
                rdss(node+0x210),e->pin_center[0],e->pin_center[1]);
        e->pin_pos[0]=target;
        float position[4]={target,e->pin_pos[1],rdss(node+0xc8),rdss(node+0xcc)};
        call(cpu,UINT64_C(0x140F99F00),node,position,0,0,0);
    }
}
static void phone_fix_reassert(CPU *cpu){
    phone_layout_registry *r=&phone_fix_registry;
    unsigned mode=applied_scale>100&&r->capacity?phone_fix_pin_enabled():0;
    if(!mode)return;
    for(unsigned i=0;i<r->slots;++i){
        uint64_t node=r->identities[i].node;if(!node)continue;
        phone_fix_saved *e=PHONE_FIX_SLOT(r,i);
        if(e->node!=node||!e->active||e->pin_pass!=phone_fix_pass||!e->pin_bits||!phone_ui_fix(e->bit))continue;
        uint64_t type=rd64(node);
        if(type<GVA(0x141C00000)||type>=GVA(0x142500000)||rd32(node+0x1e4)!=e->id)continue;
        if((mode&2)&&(e->pin_bits&4)&&type==GVA(0x141DED7D8)&&!rd8(node+0x40e)
           &&(fabsf(rdss(node+0x3a0)-e->pin_font)>.01f||fabsf(rdss(node+0x37c)-e->pin_wrap[0])>.01f
              ||fabsf(rdss(node+0x380)-e->pin_wrap[1])>.01f||rd8(node+0x384)!=e->pin_limit)){
            /* Same rebuild as mobile_message_wrap: UIText Begin/EndUpdate re-measures glyphs (+0x4d0/+0x4d4). */
            float ink=rdss(node+0x4d0),font=rdss(node+0x3a0),wrap=rdss(node+0x37c),wrap_h=rdss(node+0x380);unsigned limit=rd8(node+0x384);
            call_value(cpu,UINT64_C(0x140FB3C50),node,0);
            wrss(node+0x3a0,e->pin_font);wrss(node+0x37c,e->pin_wrap[0]);wrss(node+0x380,e->pin_wrap[1]);
            wr8(node+0x384,(unsigned char)e->pin_limit);
            call_value(cpu,UINT64_C(0x140FB4090),node,0);++phone_fix_text_repairs;
            if(phone_fix_pin_log&&phone_fix_text_repairs<=400){
                const char *name=(const char*)(uintptr_t)rd64(node+0x1d8),*pn=rd64(node+0x230)?(const char*)(uintptr_t)rd64(rd64(node+0x230)+0x1d8):0;
                fprintf(stderr,"FP_PIN_TEXT n=%u pass=%u node=%llx name=%s parent=%s font=%.2f->%.2f wrap=%.1f,%.1f->%.1f,%.1f limit=%u->%u ink=%.1f->%.1f\n",
                    phone_fix_text_repairs,phone_fix_pass,(unsigned long long)node,name?name:"",pn?pn:"",font,e->pin_font,wrap,wrap_h,
                    e->pin_wrap[0],e->pin_wrap[1],limit,e->pin_limit,ink,rdss(node+0x4d0));
            }
        }
        if((mode&1)&&(e->pin_bits&2)&&(fabsf(rdss(node+0x100)-e->pin_size[0])>.01f||fabsf(rdss(node+0x104)-e->pin_size[1])>.01f)){
            float size[4]={e->pin_size[0],e->pin_size[1],0,0};call(cpu,UINT64_C(0x140F99FB0),node,size,0,0,0);
        }
        if(!(mode&1)||!(e->pin_bits&1))continue;
        if(fabsf(rdss(node+0xf0)-e->pin_scale[0])>.0001f||fabsf(rdss(node+0xf4)-e->pin_scale[1])>.0001f){
            float scale[4]={e->pin_scale[0],e->pin_scale[1],0,1};
            memcpy((void*)(uintptr_t)(node+0xf0),scale,16);call_value(cpu,UINT64_C(0x140F95A20),node,0);
        }
        if(fabsf(rdss(node+0xc0)-e->pin_pos[0])>.01f||fabsf(rdss(node+0xc4)-e->pin_pos[1])>.01f){
            float position[4]={e->pin_pos[0],e->pin_pos[1],rdss(node+0xc8),rdss(node+0xcc)};
            call(cpu,UINT64_C(0x140F99F00),node,position,0,0,0);
        }
    }
}
/* Two recipes want two layouts of a TECH_NAME: ui_row_text row 1 looks for a font in the width of the last pass + 12,
 * then phone_fix_text looks for a scale in its own slot. Each undid the other, so every name was laid out 7-8 times in
 * every pass. Both are functions of the widget's state and of the slot: once two passes in a row ended where they
 * began, the next ones do too, and both can leave the text alone until something differs. */
static void phone_fix_text_state(uint64_t node,phone_text_fit_saved *fit){
    static const unsigned at[]={0x3a0,0x37c,0x380,0x4d0,0x4d4,0x210,0x214};
    for(unsigned i=0;i<7;++i)fit->left[i]=rdss(node+at[i]);
    fit->left[7]=applied_scale;fit->left[8]=rdss(GVA(0x142980E60));fit->left[9]=rdss(GVA(0x142980E64));
    fit->string=rd64(node+0x3e8);fit->limit=rd8(node+0x384);
}
static unsigned phone_fix_text_unchanged(const phone_text_fit_saved *a,const phone_text_fit_saved *b){
    return !memcmp(a->left,b->left,sizeof(a->left))&&a->string==b->string&&a->limit==b->limit;
}
static unsigned phone_fix_text_settled(uint64_t node){
    if(!(phone_fix_pin_enabled()&32)||!phone_fix_owned(node))return 0;
    phone_fix_saved *e=phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(*e));
    phone_text_fit_saved now;phone_fix_text_state(node,&now);
    /* A pass that begins somewhere else (the engine asked for another size) and ends here again proves nothing: row 1
     * keeps the size it began with, and would go on from it. */
    if(!phone_fix_text_unchanged(&now,&e->fit))e->fit.same=0;
    return e->fit.same>=2;
}
/* Rebuild native glyph metrics after changing wrap; fit the measured paragraph to its slot.
 * Font objects and native strings are never replaced, so scale-off restores their original metrics. */
static float phone_fix_text(CPU *cpu,uint64_t node,uint64_t bit,float x,float y,float w,float cap,float scale){
    if(!node||rd64(node)!=GVA(0x141DED7D8)||cap<=0)return 0;
    if(!phone_fix_mark(node,bit))return 0;
    phone_fix_saved *e=phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(*e));
    phone_text_fit_saved now={.asked={w,cap,scale}};
    if(phone_fix_pin_enabled()&32){
        phone_fix_text_state(node,&now);
        if(e->fit.same>=2&&!memcmp(now.asked,e->fit.asked,sizeof(now.asked))&&phone_fix_text_unchanged(&now,&e->fit)){
            phone_fix_box(cpu,node,bit,x,y,w,fmaxf(1,e->fit.height),e->fit.scale);return e->fit.height;
        }
    }
    float measured=1;
    for(unsigned fit=0;fit<8;++fit){
        mobile_message_wrap(cpu,node,w/scale,0,1);
        measured=rdss(node+0x4d4);
        if(!isfinite(measured)||measured<=0)measured=fmaxf(1,rdss(node+0x104));
        float ink=rdss(node+0x4d0);
        if(!isfinite(ink)||ink<=0)ink=w/scale;
        if(measured*scale<=cap+.01f&&ink*scale<=w+.01f)break;
        /* A fixed .35 minimum could leave long captions painting outside their
         * allocated tier. Fit both native measurements, including unbroken words. */
        float next=fmaxf(.01f,fminf(scale,fminf(cap/measured,w/ink)));
        if(next==scale)break;scale=next;
    }
    float h=fminf(cap,measured*scale);
    phone_fix_box(cpu,node,bit,x,y,w,fmaxf(1,h),scale);
    phone_fix_text_state(node,&now);now.scale=scale;now.height=h;
    if(!memcmp(now.asked,e->fit.asked,sizeof(now.asked))&&phone_fix_text_unchanged(&now,&e->fit)
       &&scale==e->fit.scale&&h==e->fit.height)now.same=e->fit.same<2?e->fit.same+1:2;
    e->fit=now;return h;
}
/* UIText's measured glyph block is left aligned even with a wide wrap box. */
static void phone_fix_center_text(CPU *cpu,uint64_t node,uint64_t bit,float left,float top,float width,float cap,float scale){
    if(phone_fix_text(cpu,node,bit,left,top,width,cap,scale)<=0)return;
    float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
    float actual=sx*rdss(node+0xf0),actual_y=sy*rdss(node+0xf4),ink=rdss(node+0x4d0);
    if(!isfinite(ink)||ink<=0)ink=rdss(node+0x100);
    float pivot=rdss(node+0xd0),actual_w=rdss(node+0x100);
    phone_fix_place(cpu,node,left+fmaxf(0,width-ink*actual)*.5f,top,actual,actual_y);
    phone_fix_saved *e=phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(*e));
    if(phone_pin_trace&&node==phone_pin_trace_node)
        fprintf(stderr,"FP_PIN_TRACE C pass=%u node=%llx ink=%.2f f0=%.4f actual=%.4f sx=%.4f left=%.2f width=%.2f font=%.2f wrap=%.1f lines=%.1f"
            " tid=%d pin_x=%.2f pivot=%.2f->%.2f w=%.2f->%.2f req_w=%.2f\n",
            phone_fix_pass,(unsigned long long)node,ink,rdss(node+0xf0),actual,sx,left,width,rdss(node+0x3a0),rdss(node+0x37c),rdss(node+0x4d4),
            PHONE_TRACE_TID,e?e->pin_pos[0]:0.f,pivot,rdss(node+0xd0),actual_w,rdss(node+0x100),rdss(node+0x210));
    if(e&&e->node==node&&e->pin_pass==phone_fix_pass&&(e->pin_bits&1)&&sx>0){
        e->pin_center[0]=(left-x)/sx;e->pin_center[1]=width/sx;e->pin_bits|=8;
    }
}
/* Run at the detailed parent before iterating its children. Moving/restoring a
 * child while its old parent's loop reads next-sibling would skip other controls. */
static void phone_photo_order(CPU *cpu,uint64_t node){
    const char *name=law_photo_name(node);if(!name||strcmp(name,"SETTINGS_DETAILED"))return;
    uint64_t footer=law_photo_child(node,"darken_rightbottom");
    if(!footer){uint64_t right=law_photo_child(node,"right_bottom_panel"),help=right?law_photo_child(right,"HELP_PANEL"):0;
        footer=help?law_photo_child(help,"darken_rightbottom"):0;}
    if(!footer)return;
    if(applied_scale<=100||!phone_ui_fix(PHONE_FIX_PHOTO)){phone_fix_restore(cpu,footer);return;}
    if(rd64(footer+0x230)==node||!phone_fix_mark(footer,PHONE_FIX_PHOTO))return;
    phone_fix_saved *saved=phone_layout_find(&phone_fix_registry,footer,rd32(footer+0x1e4),sizeof(*saved));
    if(!saved->order_parent){
        saved->order_parent=rd64(footer+0x230);saved->order_parent_id=rd32(saved->order_parent+0x1e4);
        saved->order_before=rd64(footer+0x240);saved->order_before_id=saved->order_before?rd32(saved->order_before+0x1e4):0;
    }
    phone_photo_insert(cpu,node,footer,rd64(node+0x220));
}
/* Detail labels must use row origins, not the text's current alignment/animation
 * offset (V5 COST_TIME had x=-106.197). Also bound ink to the inner card if a
 * native flow is still settling. Shared by layout and queued SetPosition. */
static unsigned phone_technology_text_slot(uint64_t node,float *left,float *top,float *width,float *height,float *scale){
    const char *name=law_photo_name(node);uint64_t parent=rd64(node+0x230);
    const char *pn=parent?law_photo_name(parent):NULL;uint64_t card=law_photo_ancestor(node,"DETAILS_WINDOW");
    if(name&&pn&&!strcmp(name,"TOTAL_PROGRESS")&&!strcmp(pn,"bottom")){
        uint64_t root=law_photo_ancestor(node,"EXT_TECHNOLOGY_PANEL"),ani=root?law_photo_child(root,"ANI"):0;
        uint64_t tree=ani?law_photo_child(ani,"TECHTREE_PARENT"):0,detail=tree?law_photo_child(tree,"DETAILS_WINDOW"):0;
        float w=rdss(GVA(0x142980E60)),h=rdss(GVA(0x142980E64)),right=w-12;
        if(!root)return 0;
        if(detail&&ui_visible_chain(detail))right-=fminf(256,w*.4f)+12;
        /* This is a screen-footer label, not detail-card content. Keep its
         * original 200x30 box/font/.72 scale wholly left of the card flourish. */
        *left=right-156;*top=h-38;*width=144;*height=21.6f;*scale=.72f;return 1;
    }
    if(!name||!pn||!card)return 0;
    float lx,ly,w,h,factor=1.25f;
    if(!strcmp(name,"COST_TIME")&&!strcmp(pn,"COSTS_LAYOUT")){lx=10;ly=28;w=fmaxf(1,rdss(parent+0x100)-20);h=34;}
    else if(!strcmp(name,"NAME_TEXT")&&!strcmp(pn,"ENTRY_LAYOUT")&&law_photo_ancestor(parent,"BUILDING_ENTRY")){
        lx=0;ly=0;w=fmaxf(1,rdss(parent+0x100));h=15;
    } else if(!strcmp(name,"DESCRIPTION_TEXT")&&!strcmp(pn,"ENTRY_LAYOUT")&&law_photo_ancestor(parent,"BUILDING_ENTRY")){
        /* V7 retained displaced live offsets (49,-86)/(104,-20). The output
         * paragraph belongs below its 15-high heading and above cost y=76.
         * Fit glyphs inside this lane and pin late callbacks to the same origin. */
        lx=0;ly=20;w=fmaxf(1,rdss(parent+0x100));h=48;factor=1;
    } else if(!strcmp(name,"COUNT")&&!strcmp(pn,"ITEM")
              &&(law_photo_ancestor(node,"RESOURCES_COST_LAYOUT")||law_photo_ancestor(node,"BUILDING_COST_LAYOUT"))){
        /* Cost amount right of its 20-unit ICON. Research progress re-lays the card every tick;
         * without this slot the late SetPosition flashed "30" at the time line for a frame. */
        lx=20;ly=1;w=fmaxf(1,rdss(parent+0x100)-20);h=fmaxf(1,rdss(parent+0x104)-2);
    } else return 0;
    float x,y,sx,sy,cx,cy,csx,csy;parent_transform(node,&x,&y,&sx,&sy);parent_transform(card,&cx,&cy,&csx,&csy);
    cx+=csx*(rdss(card+0xc0)+rdss(card+0xd0)*rdss(card+0xf0));csx*=rdss(card+0xf0);
    if(sx<=0||sy<=0||csx<=0)return 0;
    float lo=cx+16*csx,hi=cx+(rdss(card+0x100)-16)*csx;
    *left=fminf(fmaxf(x+lx*sx,lo),fmaxf(lo,hi-1));*top=y+ly*sy;
    *width=fminf(w*sx,fmaxf(1,hi-*left));*height=h*sy;*scale=factor*sx;return 1;
}
/* Tree and goal-column tech names: two centred lines at the tree's .85 text scale. Shared by
 * the layout recipe and queued SetPosition (a late native position flashed a neighbour's
 * "центр" above the researching entry for a frame). */
static unsigned phone_tech_plate_enabled(void);
static unsigned phone_technology_name_slot(uint64_t node,float *left,float *top,float *width,float *height,float *scale){
    const char *name=law_photo_name(node);uint64_t parent=rd64(node+0x230);
    const char *pn=parent?law_photo_name(parent):NULL;
    if(!name||!pn||strcmp(name,"TECH_NAME")||strcmp(pn,"DESCRIPTION"))return 0;
    float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);if(sx<=0||sy<=0)return 0;
    if(law_photo_ancestor(node,"GOAL_ENTRY")){
        if(applied_scale>=200&&phone_ui_fix(PHONE_B_U06))return 0; /* The tier plate owns its text origin. */
        /* Left goal column (III, IV, V...): the 60-unit pane (x 12..72) clipped the authored one-line names. */
        mobile_layout base=law_photo_original(parent);float px,py,psx,psy;parent_transform(parent,&px,&py,&psx,&psy);
        float centre=px+psx*(base.x+(base.px+base.w*.5f)*base.sx),half=fminf(centre-12,72-centre)-1;
        if(!(half>8))return 0;
        *left=centre-half;*width=2*half;
    } else if(law_photo_ancestor(node,"TECH_ENTRY")){
        /* A one-line 26-unit cap shrank long Russian names ("Увеличение радиуса парового центра"). */
        *left=x-sx*4;*width=104*sx;
        if(phone_tech_plate_enabled()){
            /* cam28: the 102-wide plate container paints only its three image slices
             * (~92 units). Valid ink fitted to 104 still overflowed that painted plate. */
            uint64_t bg=law_photo_child(parent,"bg");float lo=INFINITY,hi=-INFINITY;unsigned count=0;
            if(bg)for(uint64_t slice=rd64(bg+0x220);slice&&count++<8;slice=rd64(slice+0x240)){
                if(rd64(slice)!=GVA(0x141DA2AA8))continue;
                float s=rdss(slice+0xf0),l=rdss(slice+0xc0)+rdss(slice+0xd0)*s,r=l+rdss(slice+0x100)*s;
                if(isfinite(l)&&isfinite(r)&&r>l){lo=fminf(lo,l);hi=fmaxf(hi,r);}
            }
            if(isfinite(lo)&&isfinite(hi)&&hi-lo>16){
                float s=rdss(bg+0xf0),origin=rdss(bg+0xc0)+rdss(bg+0xd0)*s;
                if(isfinite(s)&&s>0){*left=x+sx*(origin+(lo+4)*s);*width=(hi-lo-8)*s*sx;}
            }
        }
    } else return 0;
    *top=y+sy;*height=40*sy;*scale=.85f*sx;return 1;
}
static int phone_technology_position(CPU *cpu,void (*original)(CPU*)){
    if(applied_scale<=100||!phone_ui_fix(PHONE_FIX_TECH)||!cpu->rdx)return 0;
    uint64_t node=cpu->rcx;float left,top,w,h,s;
    const char *card_name=law_photo_name(node);
    if(!law_photo_placing&&phone_ui_fix(PHONE_TECH_CARD_TOP)&&card_name
       &&(!strcmp(card_name,"DETAILS_WINDOW")||!strcmp(card_name,"INFO_PANE_LAYOUT"))
       &&law_photo_ancestor(node,"EXT_TECHNOLOGY_PANEL")){
        phone_fix_saved *pin=phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(*pin));
        if(pin&&pin->active&&(pin->pin_bits&1)){
            uint64_t input=cpu->rdx;float position[4];memcpy(position,(void*)(uintptr_t)input,16);
            position[0]=pin->pin_pos[0];position[1]=pin->pin_pos[1];
            cpu->rdx=(uintptr_t)position;original(cpu);if(cpu->rdx==(uintptr_t)position)cpu->rdx=input;return 1;
        }
    }
    unsigned tech_name=(rd64(node)==GVA(0x141DED7D8)||rd64(node)==GVA(0x141DAD740))&&phone_technology_name_slot(node,&left,&top,&w,&h,&s);
    if(!tech_name&&(rd64(node)!=GVA(0x141DED7D8)||!phone_technology_text_slot(node,&left,&top,&w,&h,&s)))return 0;
    float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);if(sx<=0||sy<=0)return 0;
    const char *name=law_photo_name(node);
    if(tech_name||(name&&!strcmp(name,"COST_TIME"))){  /* same centred origin as the layout recipe */
        float ink=rdss(node+0x4d0),actual=sx*rdss(node+0xf0);
        if(isfinite(ink)&&ink>0&&isfinite(actual)&&actual>0)left+=fmaxf(0,w-ink*actual)*.5f;
    }
    float position[4];uint64_t input=cpu->rdx;memcpy(position,(void*)(uintptr_t)input,16);
    float pivot[2];phone_fix_pivot(node,pivot);
    position[0]=(left-x)/sx-pivot[0]*rdss(node+0xf0);
    position[1]=(top-y)/sy-pivot[1]*rdss(node+0xf4);
    /* cam12: native calls SetPosition mid-refresh, when +0x4d0 ink can differ from the recipe's, so the centred
     * names jumped 6*scale between two x values (8 dumps, 12-02). Once the recipe has pinned the node, its final
     * local position is the only truth. */
    phone_fix_saved *e=phone_fix_pin_enabled()&1?phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(*e)):NULL;
    if(e&&e->node==node&&e->active&&(e->pin_bits&1)){position[0]=e->pin_pos[0];position[1]=e->pin_pos[1];}
    if(phone_pin_trace&&node==phone_pin_trace_node)phone_pin_trace_log("H",0,position[0]);
    cpu->rdx=(uintptr_t)position;original(cpu);if(cpu->rdx==(uintptr_t)position)cpu->rdx=input;return 1;
}
static void phone_law_recipe(CPU *cpu,uint64_t node,float width,float height){
    if(applied_scale<=100)return;
    unsigned family=law_photo_family(node),bit=family==1?PHONE_FIX_LAW:PHONE_FIX_PHOTO;
    if(!phone_ui_fix(bit))return;
    const char *name=law_photo_name(node);if(!name)name="";
    uint64_t parent=rd64(node+0x230);const char *pn=parent?law_photo_name(parent):NULL;
    if(family==2){
        /* Separate native gradients cover the filter block and bottom actions.
         * Keep their original layer components while moving their rectangles. */
        float full=fmaxf(width,height*(frostpunk_display_aspect?frostpunk_display_aspect():16.f/9.f));
        if(!strcmp(name,"darken_lefttop"))phone_fix_box(cpu,node,bit,(width-full)*.5f,-32,full,height*2,1);
        else if(!strcmp(name,"darken_rightbottom")){
            /* The native sprite is rotated 180 degrees. Its position is the
             * bottom-right of the painted quad, not its top-left. */
            float x=(width-full)*.5f,y=height-112;
            if(fabsf(remainderf(rdss(node+0xe8),360))>179){x+=full;y+=112;}
            phone_fix_box(cpu,node,bit,x,y,full,112,1);
            phone_photo_backing(node);
        }
        return; /* Keep every filter's native BAR/DRAG_ELEMENT and hit callback untouched. */
    }
    uint64_t gp=parent?rd64(parent+0x230):0;const char *gn=gp?law_photo_name(gp):NULL;
    if(law_photo_full_canvas(family,name,pn,gn)
       ||(!strcmp(name,"CONTENT")&&pn&&(!strcmp(pn,"TREE_VIEW")||!strcmp(pn,"CATEGORIES_VIEW")))
       ||(!strcmp(name,"INFO_PANEL")&&pn&&!strcmp(pn,"CONTENT"))){
        phone_fix_box(cpu,node,bit,0,0,width,height,1);return;
    }
    if(!strcmp(name,"CUSTOM_CLOSE_BUTTON")&&pn&&!strcmp(pn,"ANIM")){
        if(!phone_fix_mark(node,bit))return;
        float w=law_photo_original(node).w;phone_fix_place(cpu,node,width-12-w*.8f,8,.8f,.8f);return;
    }
    if((!strcmp(name,"DARK")&&pn&&!strcmp(pn,"TREE_VIEW"))||(!strcmp(name,"BACKGROUND")&&pn&&!strcmp(pn,"CATEGORIES_VIEW"))){
        float full=fmaxf(width,height*(frostpunk_display_aspect?frostpunk_display_aspect():16.f/9.f));
        phone_fix_box(cpu,node,bit,(width-full)*.5f,0,full,height,1);
    }
    else if(law_photo_ancestor(node,"background")&&rd64(node)==GVA(0x141DA2AA8)
            &&(!strcmp(name,"bg blur")||!strcmp(name,"BackgroundBrown")||!strcmp(name,"bg"))){
        mobile_layout base=law_photo_original(node);
        float full=fmaxf(width,height*(frostpunk_display_aspect?frostpunk_display_aspect():16.f/9.f));
        float scale=fmaxf(full/1280,height/720)*1.4f;
        phone_fix_mark(node,bit);phone_fix_place(cpu,node,(width-base.w*scale)*.5f,(height-base.h*scale)*.5f,scale,scale);
    }
    else if(!strcmp(name,"TECH_NAME")&&pn&&(!strcmp(pn,"LEFT_OR_ENTRY")||!strcmp(pn,"RIGHT_OR_ENTRY"))){
        /* Split options share a 60-unit pitch; 150-unit labels collided despite
         * correct icon centres. Fit each glyph block to its own 54-unit lane. */
        mobile_layout base=law_photo_original(node);float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
        phone_fix_center_text(cpu,node,bit,x+sx*73.7f,y+sy*(base.y+base.py*base.sy),54*sx,50*sy,.42f*sx);
    } else if((!strcmp(name,"TreeClip")||!strcmp(name,"SOCIOTECHTREE"))&&law_photo_ancestor(node,"TREE_VIEW")){
        uint64_t view=law_photo_ancestor(node,"TREE_VIEW"),content=law_photo_child(view,"CONTENT");
        uint64_t info=content?law_photo_child(content,"INFO_PANEL"):0;
        phone_fix_box(cpu,node,bit,2,52,info&&ui_visible_chain(info)?width*.22f-4:width-4,height-56,1);
    } else if(law_photo_ancestor(node,"INFO_PANEL")){
        law_photo_geometry g=law_phone_measure(width,height);
        float left=g.table_left,tw=width*.43f-16,art_left=width-12-g.art_size;
        if(!strcmp(name,"SFX_MASK")&&pn&&!strcmp(pn,"INFO_PANEL")){
            uint64_t art=law_photo_child(node,"BIG_PICTURE");
            uint64_t table=law_photo_child(node,"Table");
            if(art){mobile_layout base=law_photo_original(art);float s=g.art_size/800;
                phone_fix_mark(node,bit);phone_fix_place(cpu,node,art_left-base.x*s,60-base.y*s,s,s);}
            else if(table){mobile_layout base=law_photo_original(table);
                phone_fix_mark(node,bit);phone_fix_place(cpu,node,left-base.x*g.table_scale,g.table_top-base.y*g.table_scale,g.table_scale,g.table_scale);}
        } else if(!strcmp(name,"SFX_MAIN")&&pn&&!strcmp(pn,"SFX_MASK")){
            uint64_t art=law_photo_child(parent,"BIG_PICTURE");
            if(art){mobile_layout base=law_photo_original(art);float s=g.art_size/800;
                phone_fix_mark(node,bit);phone_fix_place(cpu,node,art_left-base.x*s,60-base.y*s,s,s);}
        } else if(!strcmp(name,"BIG_PICTURE")){
            phone_fix_mark(node,bit);phone_fix_place(cpu,node,art_left,60,g.art_size/800,g.art_size/800);
        } else if(!strcmp(name,"Table")){phone_fix_mark(node,bit);phone_fix_place(cpu,node,left,g.table_top,g.table_scale,g.table_scale);}
        else if(!strcmp(name,"TECH_NAME_TEXT"))phone_fix_text(cpu,node,bit,left,46,tw,45,.72f);
        else if(!strcmp(name,"TECH_DESCRIPTION_TEXT"))phone_fix_text(cpu,node,bit,left,94,tw,87,.85f);
        else if(!strcmp(name,"ACTIVATE_SOCIOTECH_BUTTON")){
            float s=fminf(1,tw/220);phone_fix_mark(node,bit);
            phone_fix_place(cpu,node,left+(tw-220*s)*.5f,186,s,s);
        } else if(!strcmp(name,"TIME_COST_TEXT"))phone_fix_text(cpu,node,bit,left,230,tw,40,1.05f);
        else if(rd64(node)==GVA(0x141DA2AA8)&&((pn&&!strcmp(pn,"Table")&&!name[0])
                ||(pn&&!strcmp(pn,"SFX_MASK")&&(!strcmp(name,"Line")||!strcmp(name,"Square")||!strcmp(name,"Corner"))))){
            /* Desktop paper flourishes no longer bound the recomposed text column. */
            phone_fix_flags(cpu,node,bit,1,1);
        }
        else if(rd64(node)==GVA(0x141DA74C8)&&pn&&!strcmp(pn,"Table")){
            phone_fix_box(cpu,node,bit,left-4,264,tw+8,height-272,1);
            if(technology_remember(node)){
                uint32_t missing=0x04000010&~rd32(node+0x1e0);
                if(missing)call_value(cpu,UINT64_C(0x140EC0F60),node,missing);
                wr32(node+0x370,1);
            }
        }
        else if(!strcmp(name,"OUTPUT_LAYOUT")&&parent&&rd64(parent)==GVA(0x141DA74C8)&&gn&&!strcmp(gn,"Table")){
            /* The anonymous scroll pane was formerly skipped before this recipe.
             * Fit its measured native flow, including multiline benefits, inside
             * the remaining screen height without changing the native strings. */
            float h=fmaxf(1,rdss(node+0x104)),w=fmaxf(1,rdss(node+0x100));
            float s=fminf(.85f,fminf((height-276)/h,(tw-4)/w));
            if(phone_fix_mark(node,bit))phone_fix_place(cpu,node,left+2,266,s,s);
        }
        else if(!strcmp(name,"UNLOCKS_PANEL"))phone_fix_box(cpu,node,bit,art_left,72+g.art_size,g.art_size,66*g.art_size/350,g.art_size/350);
        else if(!strcmp(name,"ciemniawka"))phone_fix_box(cpu,node,bit,left-8,40,tw+16,height-48,1);
        else if(!strcmp(name,"COOLDOWN_ACTIVE_PANEL")||!strcmp(name,"GENERATOR_NOT_BUILT_PANEL")||!strcmp(name,"LAW_IMPOSED_PANEL")){
            phone_fix_mark(node,bit);phone_fix_place(cpu,node,left+(tw-170)*.5f,188,1,1);
        }
    }
}
/* cam7 on RMX3851: resizing the painted plate children made names and plates alternate between two
 * states (two writers per pass, fixed cam16). gen35 cam18: on by default (stretches the painted slices too,
 * 0 px flicker on .103); debug.fp.tech_plate=0 turns it off. */
static unsigned phone_tech_plate_enabled(void){
    static unsigned calls,value;
    if(!(calls++&1023)){
        value=1;
#ifdef __ANDROID__
        char text[PROP_VALUE_MAX]={0};
        if(__system_property_get("debug.fp.tech_plate",text)>0)value=text[0]!='0';
#endif
    }
    return value;
}
static void phone_technology_recipe(CPU *cpu,uint64_t node,float width,float height){
    if(applied_scale<=100||!phone_ui_fix(PHONE_FIX_TECH))return;
    const unsigned bit=PHONE_FIX_TECH;
    const char *name=law_photo_name(node);if(!name)return;
    uint64_t parent=rd64(node+0x230);const char *pn=parent?law_photo_name(parent):NULL;
    float cell=(width-24)/4,details=fminf(256,width*.4f),tree_right=width-12;
    uint64_t root=law_photo_ancestor(node,"EXT_TECHNOLOGY_PANEL"),ani=root?law_photo_child(root,"ANI"):0;
    uint64_t tree_parent=ani?law_photo_child(ani,"TECHTREE_PARENT"):0;
    uint64_t card=tree_parent?law_photo_child(tree_parent,"DETAILS_WINDOW"):0;
    if(card&&ui_visible_chain(card))tree_right-=details+12;
    if(!strcmp(name,"TITLE")&&pn&&!strcmp(pn,"top")){
        /* Centre the actual native wrap box within [frame-left, close-right]. */
        float w=fminf(340,width-176),s=.82f;
        uint64_t close=law_photo_child(parent,"CLOSE_BUTTON");
        float close_width=close?law_photo_original(close).w:164;
        phone_fix_center_text(cpu,node,bit,(4+width-144+close_width*.8f-w)*.5f,10,w,30,s);
    } else if(!strcmp(name,"CLOSE_BUTTON")&&pn&&!strcmp(pn,"top")){
        phone_fix_mark(node,bit);phone_fix_place(cpu,node,width-144,10,.8f,.8f);
    } else if(!strcmp(name,"TABS_LAYOUT"))phone_fix_box(cpu,node,bit,12,48,width-24,42,1);
    else if(!strcmp(name,"TAB_BUTTON")&&pn&&!strcmp(pn,"TABS_LAYOUT"))phone_fix_box(cpu,node,bit,12+technology_tab_index(node)*cell,48,cell-4,42,1);
    else if(!strcmp(name,"clip")&&pn&&!strcmp(pn,"TAB_BUTTON"))phone_fix_box(cpu,node,bit,12+technology_tab_index(parent)*cell,48,cell-4,42,1);
    else if((!strcmp(name,"show_anim")||!strcmp(name,"move_anim"))&&law_photo_ancestor(node,"TAB_BUTTON")){
        /* The selected tab's move_anim slides (4,-9) after the recipe placed its label: hold both animation
         * parents at their parent's origin; all tab content is placed absolutely below them. */
        float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
        if(sx>0&&sy>0&&phone_fix_mark(node,bit))phone_fix_place(cpu,node,x,y,sx,sy);
    }
    else if(!strcmp(name,"move_anim_diamondandcog")&&pn&&!strcmp(pn,"TAB_BUTTON")){
        phone_fix_mark(node,bit);phone_fix_place(cpu,node,12+technology_tab_index(parent)*cell+cell*.5f-59.5f*.6f,54,.6f,.6f);
    } else if(!strcmp(name,"NAME_TEXT")&&law_photo_ancestor(node,"TAB_BUTTON")){
        uint64_t tab=law_photo_ancestor(node,"TAB_BUTTON");
        /* Food/health/shelter: the visible plate is narrower than its tab cell.
         * Start four units inside it and allow the same two lines as exploration. */
        if(phone_ui_fix(PHONE_A_U05))
            phone_fix_center_text(cpu,node,bit,20+technology_tab_index(tab)*cell,65,cell-20,25,1.25f);
        else phone_fix_center_text(cpu,node,bit,16+technology_tab_index(tab)*cell,70,cell-12,20,1.25f);
    } else if(law_photo_ancestor(node,"TAB_BUTTON")&&rd64(node)==GVA(0x141DA2AA8)
              &&(!strcmp(name,"background")||!strcmp(name,"gradient")||!strcmp(name,"stroke"))){
        uint64_t tab=law_photo_ancestor(node,"TAB_BUTTON");
        phone_fix_box(cpu,node,bit,12+technology_tab_index(tab)*cell,48,cell-4,42,1);
    } else if((!strcmp(name,"TECHTREE")||!strcmp(name,"GOAL_ENTRIES_SCROLL_PANE"))&&rd64(node)==GVA(0x141DA74C8)){
        phone_fix_box(cpu,node,bit,!strcmp(name,"TECHTREE")?78:12,98,!strcmp(name,"TECHTREE")?tree_right-92:(applied_scale>=200&&phone_ui_fix(PHONE_B_U06)?92:60),height-158,.72f);
    } else if(!strcmp(name,"HORIZONTAL_SCROLL_BAR")){
        phone_fix_box(cpu,node,bit,78,height-58,tree_right-78,23*.7f,.7f);phone_scroll_refresh(cpu,node);
        phone_fix_flags(cpu,node,bit,2,0);
    } else if(!strcmp(name,"VERTICAL_SCROLL_BAR")){
        /* This native bar is rotated 90 degrees; width is its vertical length. */
        phone_fix_box(cpu,node,bit,tree_right,98,height-158,23*.7f,.7f);phone_scroll_refresh(cpu,node);
        phone_fix_flags(cpu,node,bit,2,0);
    } else if(!strcmp(name,"DETAILS_WINDOW")){
        uint64_t main=law_photo_child(node,"MAIN_LAYOUT"),info=main?law_photo_child(main,"INFO_PANE_LAYOUT"):0;
        float content=info?rdss(info+0x104):303;
        if(!isfinite(content)||content<1)content=303;
        if(phone_ui_fix(PHONE_TECH_CARD_TOP)){
            /* The native flow centres INFO_PANE_LAYOUT in a 520-unit preview
             * spacer. Own both transforms: fit the visible card alone and pin
             * its painted stroke below the category row, independent of text. */
            uint64_t tabs=law_photo_child(parent,"TABS_LAYOUT");
            float tx=0,ty=0,tsx=1,tsy=1;
            if(tabs)parent_transform(tabs,&tx,&ty,&tsx,&tsy);
            float tab_bottom=tabs?ty+tsy*(rdss(tabs+0xc4)+(rdss(tabs+0xd4)+rdss(tabs+0x104))*rdss(tabs+0xf4)):90;
            /* Reference gaps are 30/20 px on the 1264-high design surface;
             * scale them with the window rather than fixing a screen y. */
            float pixel=height/1264.f;
            /* The tab plate's painted edge is 2.3 authored units inside its
             * allocation. The card's nine-slice stroke starts painting four
             * units below INFO_PANE's origin (transparent texture padding).
             * Align painted edges, so a change of fit scale cannot move the top. */
            float top=tab_bottom-2.3f+30*pixel,bottom=height-52-20*pixel;
            float s=fminf(details/317,fmaxf(.01f,(bottom-top)/(content+12)));
            /* Inner frame is 28 units inside the canvas edge; centre the
             * column between it and the tree scrollbar, independently of fit. */
            float centre=(tree_right+width-28)*.5f;
            if(phone_fix_mark(node,PHONE_TECH_CARD_TOP))
                phone_fix_place(cpu,node,centre-154*s,top-4*s,s,s);
            return;
        }
        float s=fminf(details/317,(height-112)/(content+12));
        float top=98;
        if(phone_ui_fix(PHONE_A_U07)){
            /* INFO_PANE starts below MAIN_LAYOUT's preview spacer. The old
             * height omitted that spacer, leaving the footer below the display. */
            float offset=main&&info?rdss(main+0xc4)+rdss(main+0xd4)*rdss(main+0xf4)
                +(rdss(info+0xc4)+rdss(info+0xd4)*rdss(info+0xf4))*rdss(main+0xf4):0;
            float bottom=(offset+content+8)*s;
            top=fmaxf(8,fminf(top,height-8-bottom));
            if(bottom>height-16){float fit=fmaxf(.85f,(height-16)/bottom);s*=fit;top=8;}
        }
        phone_fix_box(cpu,node,bit,width-(phone_ui_fix(PHONE_A_U07)?16:12)-324*s,top,317*s,(content+12)*s,s);
    } else if(!strcmp(name,"INFO_PANE_LAYOUT")&&law_photo_ancestor(node,"DETAILS_WINDOW")&&phone_ui_fix(PHONE_TECH_CARD_TOP)){
        uint64_t card=law_photo_ancestor(node,"DETAILS_WINDOW");
        float x,y,sx,sy;parent_transform(card,&x,&y,&sx,&sy);
        float scale=sx*rdss(card+0xf0);
        float left=x+sx*(rdss(card+0xc0)+rdss(card+0xd0)*rdss(card+0xf0));
        float top=y+sy*(rdss(card+0xc4)+rdss(card+0xd4)*rdss(card+0xf4));
        if(phone_fix_mark(node,PHONE_TECH_CARD_TOP))phone_fix_place(cpu,node,left,top,scale,scale);
    } else if(!strcmp(name,"TIER_PANEL")&&law_photo_ancestor(node,"TECHTREE")){
        mobile_layout base=law_photo_original(node);float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
        phone_fix_box(cpu,node,bit,x+sx*(base.x+base.px*base.sx),y+sy*(base.y+base.py*base.sy),base.w*sx,88*sy,sx);
    } else if((!strcmp(name,"Table_stroke")||!strcmp(name,"Table_BG"))&&law_photo_ancestor(node,"TIER_PANEL")){
        /* Resizing TIER_PANEL alone leaves its three-slice border at y=69,
         * through the captions. Resize the actual painted slices as well. */
        float x,y,sx,sy,tx,ty,tsx,tsy;parent_transform(node,&x,&y,&sx,&sy);
        uint64_t tier=law_photo_ancestor(node,"TIER_PANEL");parent_transform(tier,&tx,&ty,&tsx,&tsy);
        float top=ty+tsy*(rdss(tier+0xc4)+rdss(tier+0xd4)*rdss(tier+0xf4)),s=tsy*rdss(tier+0xf4);
        mobile_layout base=law_photo_original(node);
        phone_fix_box(cpu,node,bit,x+sx*(base.x+base.px*base.sx),top+s,base.w*fabsf(sx*base.sx),87*s,s);
    } else if(!strcmp(name,"DESCRIPTION")&&law_photo_ancestor(node,"TECH_ENTRY")){
        mobile_layout base=law_photo_original(node);float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
        float centre=x+sx*(base.x+(base.px+base.w*.5f)*base.sx);
        phone_fix_box(cpu,node,bit,centre-52*sx,y+sy*(base.y+base.py*base.sy),104*sx,40*sy,sx);
    } else if((!strcmp(name,"blur")||!strcmp(name,"bg")||!strcmp(name,"stroke"))&&pn&&!strcmp(pn,"DESCRIPTION")
              &&law_photo_ancestor(node,"TECH_ENTRY")&&phone_tech_plate_enabled()){
        /* The painted plate kept its authored one-line 102x23 inside the 104x40 DESCRIPTION, so the
         * second line of a wrapped name hung below it (cam3 on RMX3851). Follow the wrapped ink. */
        mobile_layout base=law_photo_original(node);float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
        /* +0x4d4 can still hold the one-line ink here (the plate children run before their TECH_NAME sibling
         * re-wraps): "Паровой центр" had ink 23 with a 46-tall text box (dump q1plate1). Use the larger. */
        uint64_t text=law_photo_child(parent,"TECH_NAME");float ink=text?fmaxf(rdss(text+0x4d4),rdss(text+0x104)):0;
        float h=isfinite(ink)&&ink>0?fminf(44,fmaxf(base.h,ink*.85f+5)):base.h;
        phone_fix_box(cpu,node,bit,x+sx,y+sy*base.y,102*sx,h*sy,sx);
        /* gen35 (dump q1plate1 + overlay q1-run/plate-rects.png): what is painted is not this container but its
         * three-slice image children (cap 12 / middle / cap 12, fixed 26 tall), so the resize alone drew nothing.
         * Stretch every slice by the container's extra height, same pass, same writer. */
        float extra=h-base.h;unsigned count=0;
        if(extra>.5f)for(uint64_t slice=rd64(node+0x220);slice&&count++<8;slice=rd64(slice+0x240)){
            if(rd64(slice)!=GVA(0x141DA2AA8))continue;
            mobile_layout sb=law_photo_original(slice);if(sb.h<=0)continue;
            float px,py,psx,psy;parent_transform(slice,&px,&py,&psx,&psy);
            phone_fix_box(cpu,slice,bit,px+psx*rdss(slice+0xc0),py+psy*sb.y,rdss(slice+0x100)*psx,(sb.h+extra)*psy,psx);
        }
    } else if(!strcmp(name,"TECH_NAME")&&pn&&!strcmp(pn,"DESCRIPTION")){
        float left,top,w,h,s;
        if(phone_technology_name_slot(node,&left,&top,&w,&h,&s))phone_fix_center_text(cpu,node,bit,left,top,w,h,s);
    } else if(!strcmp(name,"TOTAL_PROGRESS")&&pn&&!strcmp(pn,"bottom")){
        float left,top,w,h,s;
        if(phone_technology_text_slot(node,&left,&top,&w,&h,&s)&&phone_fix_mark(node,bit))
            phone_fix_place(cpu,node,left,top,.72f,.72f);
    } else if(!strcmp(name,"CITY_RESOURCES_LAYOUT")){
        /* gen35 2a: the tree's opening animation slides this row in on its AUTHORED position (local -136,0 in
         * top, hud10 dump) and the renderer follows the animation, not +C0, for ~1.2 s: forcing +C0 to the phone
         * spot drew the row top-left for that time, then it jumped (cam19-cam22); hiding it only delayed the slide
         * (cam23). Never force animated nodes (11-17 lesson): keep +C0 authored and carry the phone offset in the
         * pivot (drawn = pos + pivot*scale), so the authored slide ends at the phone spot. debug.fp.res_pivot=0 off. */
        static unsigned calls,pivot_mode=1;
#ifdef __ANDROID__
        if(!(calls++&255)){char text[PROP_VALUE_MAX]={0};pivot_mode=__system_property_get("debug.fp.res_pivot",text)>0?(unsigned)atoi(text):3;}
#endif
        /* gen36: during the slide the renderer also uses the AUTHORED local scale (1), not ours (.85/sy, sy~.72):
         * pivot*1 vs pivot*1.18 left the slide ending ~45 units above the spot, then it snapped (cam24 frames 2-4
         * converge to y~990 px, rest 1142 px). Mode 2 keeps the authored scale and computes the pivot
         * with it, so animation end == rest; the row is drawn at the parent scale. Mode 1 = cam24 (.85). */
        mobile_layout base=law_photo_original(node);
        if(!pivot_mode||!phone_fix_mark(node,bit)||!law_photo_remember(node)){phone_fix_mark(node,bit);phone_fix_place(cpu,node,24,height-52,.85f,.85f);}
        else {
            unsigned placing=law_photo_placing;law_photo_placing=1;law_photo_unanchor(cpu,node);
            wr32(node+0x138,0);wr32(node+0x13c,0);
            float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
            if(sx>0&&sy>0){
                /* gen36 cam26: mode 2 left the slide path unchanged (pivot*scale is the same product) and the
                 * snap stayed: the pivot IS applied during the slide (x lands exactly), but the slide ends ~43
                 * canvas units above base.y, and our per-pass SetPosition(base) is the snap. Mode 3 (default):
                 * never write +C0, pivot from the LIVE +C0, so animation end and rest agree. */
                if(pivot_mode==3){base.x=rdss(node+0xc0);base.y=rdss(node+0xc4);}
                if(pivot_mode==3&&phone_pin_trace){
                    static float last_x=1e9f,last_y=1e9f;static unsigned lines;
                    if(lines<60&&(fabsf(base.x-last_x)>.01f||fabsf(base.y-last_y)>.01f)){
                        mobile_layout orig=law_photo_original(node);lines++;last_x=base.x;last_y=base.y;
                        fprintf(stderr,"FP_RES_TRACE pass=%u live=%.2f,%.2f orig=%.2f,%.2f parent=%.2f,%.2f s=%.3f,%.3f alpha=%.3f\n",
                                phone_fix_pass,base.x,base.y,orig.x,orig.y,x,y,sx,sy,rdss(node+0x12c));
                    }
                }
                float scale[4]={pivot_mode!=2?.85f/sx:base.sx,pivot_mode!=2?.85f/sy:base.sy,0,1};
                if(!(scale[0]>0))scale[0]=1;
                if(!(scale[1]>0))scale[1]=1;
                if(fabsf(rdss(node+0xf0)-scale[0])>.0001f||fabsf(rdss(node+0xf4)-scale[1])>.0001f){
                    call(cpu,UINT64_C(0x140EC46E0),node,scale,0,0,0);
                    memcpy((void*)(uintptr_t)(node+0xf0),scale,16);call_value(cpu,UINT64_C(0x140F95A20),node,0);
                }
                float pivot_x=((24-x)/sx-base.x)/scale[0],pivot_y=((height-52-y)/sy-base.y)/scale[1];
                if(fabsf(rdss(node+0xd0)-pivot_x)>.01f||fabsf(rdss(node+0xd4)-pivot_y)>.01f){
                    wrss(node+0xd0,pivot_x);wrss(node+0xd4,pivot_y);call_value(cpu,UINT64_C(0x140F95A20),node,0);
                }
                if(pivot_mode!=3&&(fabsf(rdss(node+0xc0)-base.x)>.01f||fabsf(rdss(node+0xc4)-base.y)>.01f)){
                    float position[4]={base.x,base.y,rdss(node+0xc8),rdss(node+0xcc)};
                    call(cpu,UINT64_C(0x140EC3FD0),node,position,0,0,0);call(cpu,UINT64_C(0x140F99F00),node,position,0,0,0);
                }
                phone_fix_saved *e=phone_layout_find(&phone_fix_registry,node,rd32(node+0x1e4),sizeof(phone_fix_saved));
                if(e&&e->node==node){
                    if(e->pin_pass!=phone_fix_pass){e->pin_pass=phone_fix_pass;e->pin_bits=0;}
                    e->pin_bits|=1;e->pin_pos[0]=base.x;e->pin_pos[1]=base.y;
                    e->pin_scale[0]=rdss(node+0xf0);e->pin_scale[1]=rdss(node+0xf4);
                }
            }
            law_photo_placing=placing;
        }
    } else if(!strcmp(name,"COUNT")&&pn&&!strcmp(pn,"ITEM")&&law_photo_ancestor(node,"DETAILS_WINDOW")
              &&(law_photo_ancestor(node,"RESOURCES_COST_LAYOUT")||law_photo_ancestor(node,"BUILDING_COST_LAYOUT"))){
        /* V4's research COUNT had drifted to y=108.5 inside a 23-high ITEM,
         * over the building prose. Position from its resource row, never from
         * the already adapted text position. Keep the first 20 units for ICON. */
        float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
        float w=fmaxf(1,rdss(parent+0x100)-20),h=fmaxf(1,rdss(parent+0x104)-2);
        phone_fix_text(cpu,node,bit,x+20*sx,y+sy,w*sx,h*sy,1.25f*sx);
    } else if(law_photo_ancestor(node,"DETAILS_WINDOW")&&rd64(node)==GVA(0x141DED7D8)){
        float left,top,w,h,s;
        if(phone_technology_text_slot(node,&left,&top,&w,&h,&s)){
            /* Research time under the costs: two centred lines at 1.25, not one shrunken left line. */
            if(!strcmp(name,"COST_TIME"))phone_fix_center_text(cpu,node,bit,left,top,w,h,s);
            else phone_fix_text(cpu,node,bit,left,top,w,h,s);
            return;
        }
        /* Supporting labels were 10/12 units, smaller than the approved 20-unit description.
         * Grow only within their own measured slot; the native flow still owns row positions. */
        if(!strcmp(name,"COST_TIME")||!strcmp(name,"DESCRIPTION_TEXT")||!strcmp(name,"NAME_TEXT")||!strcmp(name,"COUNT")){
            float x,y,sx,sy;parent_transform(node,&x,&y,&sx,&sy);
            float nx=x+sx*(rdss(node+0xc0)+rdss(node+0xd0)*rdss(node+0xf0));
            float ny=y+sy*(rdss(node+0xc4)+rdss(node+0xd4)*rdss(node+0xf4));
            mobile_layout base=law_photo_original(node);
            phone_fix_text(cpu,node,bit,nx,ny,base.w*sx,fmaxf(base.h*sy,14),sx*1.25f);
        }
    }
}
typedef struct {float left,top,width;} phone_flash_slot;
static phone_flash_slot phone_newsflash_slot(float width,float height){
    /* At UI200 the tutorial ribbon paints through canvas x145. Reserve that
     * lane plus 15 units, and keep the original vertical band above objectives.
     * Dropping the entire toast below the ribbon doesn't leave room for its
     * lower rule and close target above the quest. Fit into the right lane on
     * a narrow canvas, but keep the original centre when there is space. */
    const float hud_right=145, gap=15, margin=16;
    float aspect=frostpunk_display_aspect?frostpunk_display_aspect():16.f/9.f;
    float visible_right=width-fmaxf(0,(width-height*aspect)*.5f);
    float lane=hud_right+gap,w=fminf(500,visible_right-lane-margin);
    return (phone_flash_slot){fmaxf(lane,fminf((width-w)*.5f,visible_right-margin-w)),height*.20f,w};
}
/* Q21: 141A55320 looks up FRAME and retains it at controller +0xd0;
 * 141A55184 (also dequeue) attaches the pooled COMMENT_PANEL to that holder.
 * Dock the holder even when empty. Only its transform is phone-owned: native
 * still lays out the portrait, button, nine-slice and clip in parent-local units,
 * and owns COMMENT_PANEL/text_anim Position, bg Size and older-card restacking. */
static void phone_resident_frame(CPU *cpu,uint64_t frame,float width,float height){
    if(!frame)return;
    phone_fix_restore(cpu,frame);
    if(applied_scale<=100||!phone_ui_fix(PHONE_FIX_SIGNING))return;
    float aspect=frostpunk_display_aspect?frostpunk_display_aspect():16.f/9.f;
    float inset=fmaxf(0,(width-height*aspect)*.5f);
    /* COMMENT_PANEL Position is not its top left. The measured SHOW art
     * ends ~287 units from FRAME, consistent with the half-size pivot:
     * 410 - .87*277.5/2. HIDE button bottom is 86 + .87*(24+11+46.08
     * - 60.9/2) = 130.05. Keep that entire sweep inside the canvas and
     * the settled row below the adoption emblem, above bottom controls. */
    const float art_right=292,hide_bottom=131;
    float zoom=fminf(1.10f,(width-2*inset-24)/302),x,y,sx,sy;
    parent_transform(frame,&x,&y,&sx,&sy);
    if(zoom<=0||height<=160||sx<=0||sy<=0)return;
    uint32_t id=rd32(frame+0x1e4);
    phone_fix_saved *old=phone_layout_find(&phone_fix_registry,frame,id,sizeof(*old));
    unsigned taking=!old||!old->active;
    if(!phone_fix_mark(frame,PHONE_FIX_SIGNING))return;
    phone_fix_saved *saved=phone_layout_find(&phone_fix_registry,frame,id,sizeof(*saved));
    law_photo_saved *base=phone_layout_find(&law_photo_registry,frame,id,sizeof(*base));
    saved->placement_only=1;
    float cx=rdss(frame+0xc0),cy=rdss(frame+0xc4),csx=rdss(frame+0xf0),csy=rdss(frame+0xf4);
    if(taking||cx!=saved->pin_pos[0]||cy!=saved->pin_pos[1]){base->base.x=cx;base->base.y=cy;}
    if(taking||csx!=saved->pin_scale[0]||csy!=saved->pin_scale[1]){base->base.sx=csx;base->base.sy=csy;}
    saved->pin_scale[0]=zoom/sx;saved->pin_scale[1]=zoom/sy;
    saved->pin_pos[0]=(width-inset-12-art_right*zoom-x)/sx-rdss(frame+0xd0)*saved->pin_scale[0];
    saved->pin_pos[1]=(height-5-hide_bottom*zoom-y)/sy-rdss(frame+0xd4)*saved->pin_scale[1];
    /* Mirror just the live transform and invalidate as the native consumer does.
     * No queued phone write can outlive release; dock, anchors, size, margins
     * and pivot stay native. Recompute from the live parent in BOTH UI phases. */
    if(cx!=saved->pin_pos[0]||cy!=saved->pin_pos[1]||csx!=saved->pin_scale[0]||csy!=saved->pin_scale[1]){
        wrss(frame+0xc0,saved->pin_pos[0]);wrss(frame+0xc4,saved->pin_pos[1]);
        wrss(frame+0xf0,saved->pin_scale[0]);wrss(frame+0xf4,saved->pin_scale[1]);
        call_value(cpu,UINT64_C(0x140F95A20),frame,0);
    }
}
static void phone_resident_screen(CPU *cpu,uint64_t screen){
    if(rd64(screen)!=GVA(0x141D7B0B0)||rd8(screen+0x2d5))return;
    if(applied_scale<=100&&!phone_fix_registry.count)return;
    uint64_t frame=law_photo_child(screen,"FRAME");if(!frame)return;
    const char *lanes[]={"HUD","SEQUENCE_HUD"};
    const char *shells[]={"EXT_SOCIAL_COMMENTS_PANEL","EXT_SEQUENCE_SOCIAL_COMMENTS_PANEL"};
    float width=rdss(GVA(0x142980E60)),height=rdss(GVA(0x142980E64));
    /* Use the named paths even while hidden. Native may reveal a shell, or
     * move its parents, during EC7240. Do not retain a tree pointer across it. */
    for(unsigned i=0;i<2;++i){
        uint64_t hud=law_photo_child(frame,lanes[i]);if(!hud)continue;
        uint64_t bottom=law_photo_child(hud,"BOTTOM");if(!bottom)continue;
        uint64_t panel=law_photo_child(bottom,"Bottom_Panel");if(!panel)continue;
        uint64_t shell=law_photo_child(panel,shells[i]);if(shell)phone_resident_frame(cpu,law_photo_child(shell,"FRAME"),width,height);
    }
}
static void phone_signing_node(CPU *cpu,uint64_t node,float width,float height){
    unsigned bit=PHONE_FIX_SIGNING;
    const char *name=law_photo_name(node);if(!name)return;
    uint64_t parent=rd64(node+0x230);const char *pn=parent?law_photo_name(parent):NULL;
    phone_flash_slot slot=phone_newsflash_slot(width,height);
    float w=slot.width,left=slot.left,top=slot.top;
    if(w<=120)return;
    if(!strncmp(name,"EXT_",4)||!strcmp(name,"FRAME")||!strcmp(name,"ANI"))phone_fix_box(cpu,node,bit,left,top,w,128,1);
    else if(!strcmp(name,"background"))phone_fix_box(cpu,node,bit,left,top,w,112,1);
    else if(pn&&!strcmp(pn,"background")&&(!strcmp(name,"bg")||!strcmp(name,"blur")))phone_fix_box(cpu,node,bit,left,top,w,112,1);
    else if(!strcmp(name,"header"))phone_fix_box(cpu,node,bit,left,top,w,32,1);
    else if(!strcmp(name,"header_bg"))phone_fix_box(cpu,node,bit,left,top,w,32,1);
    else if(!strcmp(name,"TITLE_TEXT"))phone_fix_text(cpu,node,bit,left+20,top+6,w-40,26,1.1f);
    else if(!strcmp(name,"NOTIFICATION_TEXT"))phone_fix_text(cpu,node,bit,left+20,top+42,w-40,60,1.3f);
    else if(!strcmp(name,"icon"))phone_fix_box(cpu,node,bit,left+w*.5f-18,top+102,36,36,1);
    else if(!strcmp(name,"CLOSE_BUTTON"))phone_fix_box(cpu,node,bit,left,top,w,128,1);
    else if(!strcmp(name,"left_decoration")){phone_fix_mark(node,bit);phone_fix_place(cpu,node,left,top+70,.6f,.6f);}
    else if(!strcmp(name,"right_decoration")){phone_fix_mark(node,bit);phone_fix_place(cpu,node,left+w,top+70,-.6f,.6f);}
    else if(!strcmp(name,"under_icon_line"))phone_fix_box(cpu,node,bit,left+60,top+110,w-120,2,1);
    else if(!strcmp(name,"top_line")||!strcmp(name,"bottom_line"))phone_fix_box(cpu,node,bit,left,!strcmp(name,"bottom_line")?top+112:top+32,w,1,1);
    else if(!strcmp(name,"right_arrow")){phone_fix_mark(node,bit);phone_fix_place(cpu,node,left+w-26,top+14,.7f,.7f);}
    else if(!strcmp(name,"left_arrow")){phone_fix_mark(node,bit);phone_fix_place(cpu,node,left+26,top+14,-.7f,.7f);}
}
static unsigned phone_signing_layout(CPU *cpu,uint64_t node,float width,float height,unsigned depth,unsigned *budget){
    const char *name=law_photo_name(node);if(!name)return 0;
    unsigned social=!strcmp(name,"EXT_SOCIAL_COMMENTS_PANEL")||!strcmp(name,"EXT_SEQUENCE_SOCIAL_COMMENTS_PANEL");
    unsigned flash=!strcmp(name,"EXT_NEWSFLASH_MILESTONE_NOTIFICATION_PANEL")||!strcmp(name,"EXT_NEWSFLASH_NOTIFICATION_PANEL");
    if(!social&&!flash)return 0;
    unsigned enabled=applied_scale>100&&phone_ui_fix(PHONE_FIX_SIGNING);
    if(social)return enabled; /* Do not run generic phone layout on the native cards. */
    uint64_t stack[256];unsigned count=0;stack[count++]=node;
    while(count&&*budget){uint64_t child=stack[--count];--*budget;phone_fix_restore(cpu,child);
        if(enabled)phone_signing_node(cpu,child,width,height);
        unsigned n=0;for(uint64_t c=rd64(child+0x220);c&&n++<128&&count<256;c=rd64(c+0x240))stack[count++]=c;
    }
    (void)depth;return enabled;
}

/* The native notification animation calls SetPosition between layout passes. Keep its
 * logical animation but replace the obsolete desktop target, as the legacy newsflash hook does. */
static int phone_signing_position(CPU *cpu,void (*original)(CPU*)){
    if(applied_scale<=100||!phone_ui_fix(PHONE_FIX_SIGNING)||!cpu->rdx)return 0;
    uint64_t node=cpu->rcx;const char *name=law_photo_name(node);if(!name)return 0;
    if(strcmp(name,"EXT_NEWSFLASH_NOTIFICATION_PANEL")&&strcmp(name,"EXT_NEWSFLASH_MILESTONE_NOTIFICATION_PANEL"))return 0;
    float width=rdss(GVA(0x142980E60)),height=rdss(GVA(0x142980E64)),x,y,sx,sy;
    parent_transform(node,&x,&y,&sx,&sy);if(sx<=0||sy<=0)return 0;
    phone_flash_slot slot=phone_newsflash_slot(width,height);if(slot.width<=120)return 0;
    float position[4];uint64_t input=cpu->rdx;memcpy(position,(void*)(uintptr_t)input,16);
    position[0]=(slot.left-x)/sx-rdss(node+0xd0)*rdss(node+0xf0);
    position[1]=(slot.top-y)/sy-rdss(node+0xd4)*rdss(node+0xf4);
    cpu->rdx=(uintptr_t)position;original(cpu);if(cpu->rdx==(uintptr_t)position)cpu->rdx=input;
    return 1;
}
