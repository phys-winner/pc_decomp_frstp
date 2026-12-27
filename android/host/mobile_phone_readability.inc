/* Phone review g2. Run restore BEFORE the survey and apply AFTER canvas fitting:
 * neither pass may mistake our font/flow dimensions for an authored baseline.
 * Local enable bits are projected from the shared mobile_ui_fix.inc disable mask.
 * 01 Q4, 02 Q11, 04 Q22, 08 Q29, 10 Q15, 20 Q23, 40 Q28. */
typedef struct {
    uint64_t node,type;uint32_t id;unsigned active,clip_added,hidden_added,pin,workforce_logged,position_owned;
    float left,top,pin_sx,pin_sy,authored_pos[2];
    float before[9],after[9],color[4];unsigned color_owned,color_known,saved_dock,dock_known,undocked,pinned;unsigned char limit,after_limit,sents[2],follows;
    float sent[2][6][2];unsigned sent_pass;_Atomic uint64_t moved; /* the place in one value for the two threads, inverted: 0 = none */
} phone_review_saved;
/* SetPosition (140EC3FD0) and SetScale (140EC46E0) only queue: the engine's queue thread writes +0xc0 and +0xf0 during the
 * next pass. Every pass sends the authored value (restore) and then ours, so the live value can be either one at any
 * time, also after phone_review_restore wrote the authored one. sent holds what we sent last, newest first, [0]
 * positions and [1] scales: a setter compares with what the queue will leave, not only with what it has done so far, and
 * phone_review_save never takes a value of ours for an authored one. A few passes after our last command nothing of ours
 * can arrive any more: then the live value is the engine's, whatever it is. */
static unsigned phone_review_same(const float a[2],float x,float y){return fabsf(a[0]-x)<.0001f&&fabsf(a[1]-y)<.0001f;}
static void phone_review_sent(phone_review_saved *s,unsigned pair,float x,float y){
    float (*sent)[2]=s->sent[pair];s->sent_pass=ui_pass;
    if(s->sents[pair]&&phone_review_same(sent[0],x,y))return;
    memmove(sent+1,sent,5*sizeof(*sent));sent[0][0]=x;sent[0][1]=y;if(s->sents[pair]<6)++s->sents[pair];
}
static unsigned phone_review_queued(const phone_review_saved *s,unsigned pair,float x,float y){
    return s->sents[pair]&&!phone_review_same(s->sent[pair][0],x,y);
}
static unsigned phone_review_arrived(const phone_review_saved *s){return ui_pass-s->sent_pass>8;}
/* A record lives as long as its widget: the engine takes living ones off the screen and puts them back later, the rows of a
 * table (14109A4A0, 141099F90) or a notification (141949A20). Noted again, their phone sizes would become the authored
 * ones, and what we sent for them would not be known. It never moves, the queue thread writes into it too (moved). */
static phone_review_saved phone_review_nodes[4096];
static ui_index_slot phone_review_spare[8192];
UI_TABLE(phone_review_table,"review",phone_review_nodes,phone_review_spare);
static int phone_review_find(uint64_t node){
    return ui_index_find(atomic_load_explicit(&phone_review_table.index,memory_order_acquire),8191,node,rd32(node+0x1e4));
}
static _Thread_local unsigned phone_review_placing; /* a place of ours is written now by this thread, not by the queue */
static unsigned phone_review_warning_open;
static uint64_t phone_review_screen;
static uint32_t phone_review_screen_id;
static unsigned phone_review_in_layout;
static _Atomic unsigned phone_review_dim_enabled;
/* The widgets this pass owns are a few dozen of about 40000. phone_review_path holds them and their ancestors, noted when a
 * widget is taken, so that phone_review_restore goes down only where something has to be given back. Entries keep the pass
 * that noted them; those from before phone_review_path_from, the last pass that gave back, are done with.
 * phone_review_left counts owned widgets the last complete walk could not reach (another screen, freed): they wait for
 * another screen or for the complete walk of every 64th pass. */
static ui_index_slot phone_review_path[16384];
static unsigned phone_review_path_count,phone_review_path_full,phone_review_path_from,phone_review_owned,phone_review_left;
static _Atomic float phone_a_story_height=254;
/* Small dilemma (owner 12-01): keep the phone column layout (title/description/choices at x 295..695),
 * but back it with the AUTHORED ink darkening, stretched over title, description and all choices,
 * instead of a flat rectangle; the character is larger and higher. debug.fp.dilemma hex bits (default 7):
 * 1 phone text column, 2 character box, 4 darken box, 8 flat backing rectangle, 0x10 ink splotch box
 * (debug.fp.dilemma_ink "x,y,scale" in SFX_MASK units; authored 446,-68,1, phone default centres it under
 * column + character, verified on RMX3851 12-01). Live tuning in art units:
 * debug.fp.dilemma_darken "x,y,w,h" and debug.fp.dilemma_art "dx,dy,scale" (box top-left relative to the
 * root centre). */
static float dilemma_darken[4]={85,60,820,660},dilemma_art[3]={-60,-290,.8f},dilemma_ink[3]={-340,-650,1.3f};
static unsigned dilemma_variant(void){
    static uint64_t checked;static unsigned value=0x17;uint64_t now=monotonic_ns();
    if(!checked||now-checked>UINT64_C(500000000)){
        checked=now;value=0x17;
        dilemma_darken[0]=85;dilemma_darken[1]=60;dilemma_darken[2]=820;dilemma_darken[3]=660;
        dilemma_art[0]=-60;dilemma_art[1]=-290;dilemma_art[2]=.8f;
        dilemma_ink[0]=-340;dilemma_ink[1]=-650;dilemma_ink[2]=1.3f;
#ifdef __ANDROID__
        char text[PROP_VALUE_MAX]={0};float v[4];
        if(__system_property_get("debug.fp.dilemma",text)>0)value=(unsigned)strtoul(text,NULL,16);
        if(__system_property_get("debug.fp.dilemma_darken",text)>0&&sscanf(text,"%f,%f,%f,%f",v,v+1,v+2,v+3)==4
           &&v[2]>0&&v[3]>0&&v[2]<4096&&v[3]<4096)memcpy(dilemma_darken,v,sizeof(dilemma_darken));
        if(__system_property_get("debug.fp.dilemma_art",text)>0&&sscanf(text,"%f,%f,%f",v,v+1,v+2)==3
           &&v[2]>0&&v[2]<4)memcpy(dilemma_art,v,sizeof(dilemma_art));
        if(__system_property_get("debug.fp.dilemma_ink",text)>0&&sscanf(text,"%f,%f,%f",v,v+1,v+2)==3
           &&v[2]>0&&v[2]<4)memcpy(dilemma_ink,v,sizeof(dilemma_ink));
#endif
    }
    return value;
}
/* Gather runs with the native batch active. The backing image's parent matrix
 * is MAIN's transform, also used by the relocated title/body. The authored darkening
 * image has transparent regions: resizing its bounds cannot guarantee contrast.
 * Submit a texture-free backing before the first MAIN child, without input nodes or
 * edits to its offscreen camera. Only render-side links/visibility are read. */
static void phone_review_backplate(CPU *cpu,float x,float y,float w,float h,float color[4]){
    _Alignas(16) unsigned char rect[0x110]={0};
    _Alignas(16) float matrix[16];
    memcpy(matrix,(const void*)(uintptr_t)cpu->rdx,sizeof(matrix));
    for(unsigned i=0;i<4;++i)matrix[12+i]+=x*matrix[i]+y*matrix[4+i];
    color[3]*=fminf(1,rdss(cpu->r8+12));wr32((uintptr_t)rect+0x48,1);
    wrss((uintptr_t)rect+0x100,w);wrss((uintptr_t)rect+0x104,h);
    CPU draw=*cpu;draw.rsp=(draw.rsp-1024)&~UINT64_C(15);
    draw.rcx=(uintptr_t)rect;draw.rdx=(uintptr_t)matrix;draw.r8=(uintptr_t)color;draw.r9=0;
    push64(&draw,UINT64_C(0xe5ee0010));dispatch(&draw,UINT64_C(0x140F9CFE0));
}
void fp_mobile_ui_backing(CPU *cpu){
    uint64_t node=cpu->rcx;
    const char *name=node?(const char*)(uintptr_t)rd64(node+0x1d8):NULL;
    /* Reuse the native pre-body paint callback, but draw a texture-free plate:
     * the illustration's authored gradient has holes at the ends of the lines. */
    if(name&&!strcmp(name,"ciemniawka2")&&applied_scale>100&&phone_ui_fix(PHONE_A_U28)
       &&cpu->rdx&&cpu->r8&&rdss(cpu->r8+12)>0){
        uint64_t p=node;unsigned story=0;
        for(unsigned n=0;p&&n<16;++n,p=rd64(p+0x168)){
            const char *pn=(const char*)(uintptr_t)rd64(p+0x1d8);
            if((rd32(p+0x30)&0x4002)||!(rdss(p+0x12c)>0))break;
            if(pn&&!strcmp(pn,"EXT_DILEMMA_PANEL")){story=1;break;}
        }
        if(story){
            _Alignas(16) float color[4]={0,0,0,.7f};
            phone_review_backplate(cpu,188,238,344,atomic_load(&phone_a_story_height),color);
        }
        return;
    }
    if(!name||strcmp(name,"under_text_darken_texture")||!atomic_load(&phone_review_dim_enabled)||!(dilemma_variant()&8)
       ||!cpu->rdx||!cpu->r8||!(rdss(cpu->r8+12)>0))return;
    uint64_t main=rd64(node+0x168),mask=main?rd64(main+0x168):0,root=mask?rd64(mask+0x168):0;
    const char *main_name=main?(const char*)(uintptr_t)rd64(main+0x1d8):NULL;
    const char *mn=mask?(const char*)(uintptr_t)rd64(mask+0x1d8):NULL;
    const char *rn=root?(const char*)(uintptr_t)rd64(root+0x1d8):NULL;
    if(!main_name||strcmp(main_name,"MAIN")||!mn||strcmp(mn,"SFX_MASK")||!rn||strcmp(rn,"EXT_DILEMMA_SMALL_PANEL"))return;
    const uint64_t chain[]={node,main,mask,root};
    for(unsigned i=0;i<4;++i)
        if((rd32(chain[i]+0x30)&0x4002)||!(rdss(chain[i]+0x12c)>0))return;
    _Alignas(16) unsigned char rectangle[0x110]={0};
    _Alignas(16) float matrix[16],color[4]={.015f,.020f,.025f,.90f};
    memcpy(matrix,(const void*)(uintptr_t)cpu->rdx,sizeof(matrix));
    for(unsigned i=0;i<4;++i)matrix[12+i]+=270*matrix[i]+110*matrix[4+i];
    color[3]*=fminf(1,rdss(cpu->r8+12)*rdss(node+0x12c));
    wr32((uintptr_t)rectangle+0x48,1);
    wrss((uintptr_t)rectangle+0x100,450);wrss((uintptr_t)rectangle+0x104,405);
    CPU draw=*cpu;draw.rsp=(draw.rsp-1024)&~UINT64_C(15);
    draw.rcx=(uintptr_t)rectangle;draw.rdx=(uintptr_t)matrix;draw.r8=(uintptr_t)color;draw.r9=0;
    push64(&draw,UINT64_C(0xe5ee0010));dispatch(&draw,UINT64_C(0x140F9CFE0));
}
/* Only settled UI objects may be mutated. Names also occur on controllers and
 * partially constructed templates; their virtual size callback is not a widget's. */
static unsigned phone_review_identity(uint64_t node){
    if(node<0x10000||(node&7))return 0;
    uint64_t vt=rd64(node);
    if(vt<GVA(0x141C00000)||vt>=GVA(0x142500000))return 0;
    return rd32(node+0x1e4)!=0;
}
static unsigned phone_review_node(uint64_t node){
    return phone_review_identity(node)&&!rd8(node+0x27c)&&(int32_t)rd32(node+0x278)>=0;
}
static unsigned phone_review_widget(uint64_t node){
    if(!phone_review_node(node))return 0;
    const unsigned geometry[]={0xc0,0xc4,0xd0,0xd4,0xf0,0xf4,0x100,0x104,0x210,0x214};
    for(unsigned i=0;i<sizeof(geometry)/sizeof(*geometry);++i)
        if(!isfinite(rdss(node+geometry[i]))||fabsf(rdss(node+geometry[i]))>16384)return 0;
    if(fabsf(rdss(node+0xf0))<.00001f||fabsf(rdss(node+0xf4))<.00001f)return 0;
    uint64_t vt=rd64(node);
    if((vt==GVA(0x141DED7D8)||vt==GVA(0x141DAD740))
       &&(rd8(node+0x40e)||!isfinite(rdss(node+0x3a0))||rdss(node+0x3a0)<=0
          ||rdss(node+0x100)<=0||(rdss(node+0x104)<=0
             &&!law_photo_ancestor(node,"BUILDING_BUTTON"))))return 0;
    return vt==GVA(0x141D78A60)||vt==GVA(0x141DED7D8)||vt==GVA(0x141DAD740)
        ||vt==GVA(0x141DE0A48)||vt==GVA(0x141D796F8)||vt==GVA(0x141DA2AA8)
        ||vt==GVA(0x141DA74C8)||vt==GVA(0x141D79F78)||vt==GVA(0x141DE15E0);
}
static unsigned phone_review_screen_ready(uint64_t screen){
    return phone_review_node(screen)&&rd64(screen)==GVA(0x141D7B0B0)&&!rd8(screen+0x2d5);
}
static phone_review_saved *phone_review_active(uint64_t node){
    int i=phone_review_find(node);
    return i>=0&&phone_review_nodes[i].active?&phone_review_nodes[i]:NULL;
}
/* The live value now, without waiting for the queue. */
static void phone_review_live(CPU *cpu,uint64_t node,unsigned pair,float x,float y){
    if(pair){
        float scale[4]={x,y,0,1};memcpy((void*)(uintptr_t)(node+0xf0),scale,16);
        call_value(cpu,UINT64_C(0x140F95A20),node,0);return;
    }
    float position[4]={x,y,rdss(node+0xc8),rdss(node+0xcc)};unsigned placing=phone_review_placing;
    phone_review_placing=1;call(cpu,UINT64_C(0x140F99F00),node,position,0,0,0);phone_review_placing=placing;
}
static void phone_review_place(CPU *cpu,uint64_t node,float x,float y){
    phone_review_saved *s=phone_review_active(node);if(s)s->position_owned=1;
    if(fabsf(rdss(node+0xc0)-x)<.01f&&fabsf(rdss(node+0xc4)-y)<.01f&&!(s&&phone_review_queued(s,0,x,y)))return;
    float position[4]={x,y,rdss(node+0xc8),rdss(node+0xcc)};
    unsigned placing=phone_review_placing;phone_review_placing=1;
    call(cpu,UINT64_C(0x140EC3FD0),node,position,0,0,0);phone_review_placing=placing;
    phone_review_live(cpu,node,0,x,y);if(s)phone_review_sent(s,0,x,y);
}
static void phone_review_size(CPU *cpu,uint64_t node,float w,float h){
    if(!phone_review_widget(node)||!isfinite(w)||!isfinite(h)||w<0
       ||(h<0&&!law_photo_ancestor(node,"BUILDING_BUTTON"))||w>4096||h>4096)return;
    float old_w=rdss(node+0x100),old_h=rdss(node+0x104);
    law_photo_size(cpu,node,w,h);
    /* Never dispatch F99FB0 synchronously from the walk: its virtual +1C8
     * callback caused the V5 setup SIGSEGV. Mirror just the owned dimensions
     * and proportional pivot; normal SetSize remains queued in native order. */
    if(fabsf(rdss(node+0x100)-w)>.01f||fabsf(rdss(node+0x104)-h)>.01f){
        if(isfinite(old_w)&&old_w>0)wrss(node+0xd0,rdss(node+0xd0)*w/old_w);
        if(isfinite(old_h)&&old_h>0)wrss(node+0xd4,rdss(node+0xd4)*h/old_h);
        wrss(node+0x100,w);wrss(node+0x104,h);
    }
}
static void phone_review_scale(CPU *cpu,uint64_t node,float sx,float sy){
    phone_review_saved *s=phone_review_active(node);float scale[4]={sx,sy,0,1};
    if(fabsf(rdss(node+0xf0)-sx)<=.0001f&&fabsf(rdss(node+0xf4)-sy)<=.0001f&&!(s&&phone_review_queued(s,1,sx,sy)))return;
    call(cpu,UINT64_C(0x140EC46E0),node,scale,0,0,0);if(s)phone_review_sent(s,1,sx,sy);
    if(fabsf(rdss(node+0xf0)-sx)>.0001f||fabsf(rdss(node+0xf4)-sy)>.0001f)phone_review_live(cpu,node,1,sx,sy);
}
static const unsigned phone_review_offsets[]={0xc0,0xc4,0xf0,0xf4,0x210,0x214,0x3a0,0x37c,0x380};
static unsigned phone_review_fields(uint64_t node){return rd64(node)==GVA(0x141DED7D8)||rd64(node)==GVA(0x141DAD740)?9:6;}
static ui_index_slot *phone_review_path_slot(uint64_t node,uint32_t id){
    unsigned h=ui_index_hash(node,id)&16383;
    while(phone_review_path[h].node&&(phone_review_path[h].node!=node||phone_review_path[h].id!=id))h=(h+1)&16383;
    return &phone_review_path[h];
}
static unsigned phone_review_noted(uint64_t node){
    const ui_index_slot *slot=phone_review_path_slot(node,rd32(node+0x1e4));
    return slot->node&&(int32_t)((uint32_t)slot->index-phone_review_path_from)>=0;
}
static void phone_review_note_path(uint64_t node){
    for(unsigned depth=0;node&&depth<=41;++depth,node=rd64(node+0x230)){
        uint32_t id=rd32(node+0x1e4);ui_index_slot *slot=phone_review_path_slot(node,id);
        if(slot->node&&slot->index==(int32_t)ui_pass)return; /* the rest of the way is noted too */
        if(!slot->node){
            if(phone_review_path_count==8192){phone_review_path_full=1;return;}
            ++phone_review_path_count;slot->node=node;slot->id=id;
        }
        slot->index=(int32_t)ui_pass;
    }
}
/* Whether the position (pair 0) or scale (1) is one of ours, which the queue writes after the widget was given back. A
 * pinned widget is placed by phone_review_position at the time the queue asks, and its flow is laid out from our sizes, so
 * in the pass that gave it back any other place is ours. Not in the construction panel, see there. */
static unsigned phone_review_replayed(const phone_review_saved *s,unsigned pair,float x,float y){
    if(!s->sents[pair]||phone_review_same(s->before+2*pair,x,y))return 0;
    if(!pair&&s->pinned==ui_pass)return 1;
    for(unsigned i=0;i<s->sents[pair];++i)if(phone_review_same(s->sent[pair][i],x,y))return 1;
    return 0;
}
static phone_review_saved *phone_review_save(uint64_t node){
    if(!phone_review_widget(node))return NULL;
    uint32_t id=rd32(node+0x1e4);int i=ui_table_find(&phone_review_table,node,id);
    if(i<0){
        i=ui_table_add(&phone_review_table,node,id,NULL);if(i<0)return NULL;
        phone_review_nodes[i].node=node;phone_review_nodes[i].id=id;phone_review_nodes[i].type=rd64(node);
        phone_review_nodes[i].authored_pos[0]=rdss(node+0xc0);
        phone_review_nodes[i].authored_pos[1]=rdss(node+0xc4);
    }
    phone_review_saved *s=&phone_review_nodes[i];
    if(s->type!=rd64(node))return NULL;
    if(!s->active){
        unsigned fields=phone_review_fields(node);
        if(phone_review_arrived(s)){s->sents[0]=s->sents[1]=0;atomic_store(&s->moved,0);}
        for(unsigned pair=0;pair<2;++pair){
            float x=rdss(node+phone_review_offsets[2*pair]),y=rdss(node+phone_review_offsets[2*pair+1]);
            if(!phone_review_replayed(s,pair,x,y)){s->before[2*pair]=x;s->before[2*pair+1]=y;}
            else if(ui_table_cpu)phone_review_live(ui_table_cpu,node,pair,s->before[2*pair],s->before[2*pair+1]);
        }
        for(unsigned j=4;j<fields;++j)s->before[j]=rdss(node+phone_review_offsets[j]);
        if(fields==9)s->limit=rd8(node+0x384);s->active=1;
        ++phone_review_owned;
    }
    phone_review_note_path(node);
    return s;
}
static void phone_review_restore(CPU *cpu,uint64_t node,unsigned depth,unsigned *budget,unsigned noted){
    if(depth>40||!*budget||!phone_review_node(node))return;--*budget;
    int i=phone_review_find(node);
    if(i>=0&&phone_review_nodes[i].active){
        phone_review_saved *s=&phone_review_nodes[i];float v[9];
        if(s->type!=rd64(node)){s->active=s->pin=0;--phone_review_owned;return;}
        /* Text can be temporarily pending (+40e) during the native refresh.
         * Keep its authored transaction until it is safe to restore. Dropping
         * it here adopts the still-centred phone position as a fresh baseline. */
        if(!phone_review_widget(node)){phone_review_note_path(node);return;}
        uint64_t moved=atomic_exchange(&s->moved,0);if(moved){moved=~moved;memcpy(s->before,&moved,8);}
        /* Native animation/layout runs after this pass. Restore fields we own even
         * when its setters have rewritten them; otherwise the adapted transform
         * becomes next frame's baseline and survives the kill switch. */
        /* A native flow can replay our pinned position, then restore its authored
         * value before the late snapshot. Equality of before/after does not mean
         * we did not own the field. Never adopt that replay as a new text slot. */
        for(unsigned j=0;j<phone_review_fields(node);++j){float current=rdss(node+phone_review_offsets[j]);v[j]=(j<2&&s->position_owned)||s->before[j]!=s->after[j]?s->before[j]:current;}
        s->pinned=s->pin&&!s->follows?ui_pass:0;
        s->pin=0; /* the queue thread would answer the authored position asked for here with the pinned one (phone_review_position) */
        phone_review_size(cpu,node,v[4],v[5]);
        /* A field that is not ours stays as the engine has it, also in the queue. The queue thread may have written the
         * authored scale over ours just before `after` was noted: what we sent last decides too. */
        if(phone_review_queued(s,1,s->before[2],s->before[3]))phone_review_scale(cpu,node,s->before[2],s->before[3]);
        if(s->position_owned)phone_review_place(cpu,node,v[0],v[1]);
        /* Last: the queue thread gives a docked widget the size of its parent when it executes this (140F9A4D0). */
        if(s->undocked){call_value(cpu,UINT64_C(0x140EC39C0),node,s->saved_dock);s->undocked=0;}
        if(rd64(node)==GVA(0x141DED7D8)||rd64(node)==GVA(0x141DAD740)){
            unsigned limit=rd8(node+0x384)==s->after_limit?s->limit:rd8(node+0x384);
            ui_row_rebuild(cpu,node,v[6],v[7],v[8],limit);
        }
        if(s->clip_added){call_value(cpu,UINT64_C(0x140EBE470),node,0x04000000);s->clip_added=0;}
        if(s->hidden_added){call_value(cpu,UINT64_C(0x140EBE470),node,2);s->hidden_added=0;}
        if(s->color_owned){call(cpu,UINT64_C(0x140EC3C40),node,s->color,0,0,0);s->color_owned=0;}
        s->pin=0;s->position_owned=0;s->active=0;--phone_review_owned;
    }
    unsigned count=0;
    for(uint64_t child=rd64(node+0x220);child&&count++<512&&*budget;){
        if(!phone_review_node(child)||rd64(child+0x230)!=node)break;
        uint64_t next=rd64(child+0x240);
        if(!noted||phone_review_noted(child))phone_review_restore(cpu,child,depth+1,budget,noted);
        child=next;
    }
}
/* debug.fp.ui_walk: 0 walks the whole tree every frame as before, 1 (default) only the noted ways, 2 does the latter and
 * compares it with the complete walk. */
static unsigned phone_review_walk_mode=1,phone_review_full_walks,phone_review_short_walks;
static void phone_review_list(uint64_t node,unsigned depth,unsigned *budget,unsigned noted,uint64_t *hash,unsigned *count){
    if(depth>40||!*budget||!phone_review_node(node))return;--*budget;
    int i=phone_review_find(node);
    if(i>=0&&phone_review_nodes[i].active){
        *hash=(*hash^node)*UINT64_C(0x100000001B3);++*count;
        if(phone_review_nodes[i].type!=rd64(node)||!phone_review_widget(node))return;
    }
    unsigned n=0;
    for(uint64_t child=rd64(node+0x220);child&&n++<512&&*budget;child=rd64(child+0x240)){
        if(!phone_review_node(child)||rd64(child+0x230)!=node)break;
        if(!noted||phone_review_noted(child))phone_review_list(child,depth+1,budget,noted,hash,count);
    }
}
static void phone_review_release(CPU *cpu,uint64_t screen){
    static unsigned dropped; /* deleted widgets, of which some were owned (ui_tables_sweep) */
    if(dropped!=phone_review_table.dropped){
        dropped=phone_review_table.dropped;phone_review_owned=0;
        for(unsigned i=0;i<phone_review_table.count;++i)phone_review_owned+=phone_review_nodes[i].active!=0;
        if(phone_review_left>phone_review_owned)phone_review_left=phone_review_owned;
    }
    if(phone_review_walk_mode==2){
        static unsigned passes,differ,waiting;unsigned all=50000,few=50000,a=0,b=0;uint64_t x=0,y=0;
        phone_review_list(screen,0,&all,0,&x,&a);phone_review_list(screen,0,&few,1,&y,&b);
        /* A widget that moved to another parent is found by the complete walk of the same pass; only one left over from an
         * earlier pass waits. */
        if(x!=y||a!=b){++differ;if(phone_review_owned-b<=phone_review_left&&!phone_review_path_full)++waiting;}
        if(!(passes++%600)||(differ<9&&(x!=y||a!=b)))
            fprintf(stderr,"FP_UI_WALK_VERIFY passes=%u owned=%u complete=%u/%u noted=%u/%u way=%u left=%u differ=%u waiting=%u\n",
                passes,phone_review_owned,a,50000-all,b,50000-few,phone_review_path_count,phone_review_left,differ,waiting);
    }
    static uint64_t previous;static unsigned retry,calls;++calls;
    unsigned budget=50000,complete=!phone_review_walk_mode||phone_review_path_full
        ||(phone_review_left&&(screen!=previous||retry||!(calls&63)));if(retry)--retry;
    previous=screen;
    if(!complete&&phone_review_owned){
        ++phone_review_short_walks;phone_review_restore(cpu,screen,0,&budget,1);
        complete=phone_review_owned>phone_review_left; /* something taken since the last walk is not where it was noted */
        if(phone_review_left>phone_review_owned)phone_review_left=phone_review_owned;
    }
    if(complete){
        unsigned left=phone_review_left;budget=50000;++phone_review_full_walks;phone_review_restore(cpu,screen,0,&budget,0);
        phone_review_left=phone_review_owned;if(phone_review_left>left)retry=2;
    }
    phone_review_path_from=ui_pass;
    if(phone_review_path_full){memset(phone_review_path,0,sizeof(phone_review_path));phone_review_path_count=phone_review_path_full=0;}
}
static void phone_review_rect(CPU *cpu,uint64_t node,float x,float y,float w,float h){
    if(!phone_review_save(node))return;
    phone_review_size(cpu,node,w,h);phone_review_place(cpu,node,x,y);
}
/* SetSize recomputes centred pivots. Position the final box by its top-left,
 * rather than treating a centred text/flow position as an unpivoted origin. */
static void phone_review_box(CPU *cpu,uint64_t node,float x,float y,float w,float h,float sx,float sy){
    phone_review_saved *s=phone_review_save(node);if(!s)return;
    if(law_photo_ancestor(node,"EXT_DILEMMA_SMALL_PANEL")){
        s->pin=0x20;s->left=x;s->top=y;s->pin_sx=sx;s->pin_sy=sy;
    }
    if(phone_ui_fix(PHONE_BUILD_TABS)&&law_photo_ancestor(node,"EXT_CONSTRUCTION_PANEL")){
        s->pin=0x40;s->left=x;s->top=y;s->pin_sx=sx;s->pin_sy=sy;s->follows=1;
    }
    phone_review_size(cpu,node,w,h);phone_review_scale(cpu,node,sx,sy);
    /* phone_review_restore asked for the authored size in this pass; the engine's queue can set the pivot of that size
     * after phone_review_size. Only then take the pivot of our own size (phone_fix_pivot); any other pivot is the widget's. */
    float pivot[2];phone_fix_pivot(node,pivot);
    for(unsigned i=0;i<2;++i){float live=rdss(node+0xd0+4*i);if(fabsf(live+.5f*s->before[4+i])>.02f)pivot[i]=live;}
    phone_review_place(cpu,node,x-pivot[0]*sx,y-pivot[1]*sy);
}
static int phone_review_position(CPU *cpu,void (*original)(CPU*)){
    uint64_t node=cpu->rcx;
    if(!phone_review_widget(node))return 0;
    int i=phone_review_find(node);
    unsigned event_mask=small_event_mask(node);
    if(phone_review_placing&&(event_mask||i>=0)){original(cpu);return 1;}
    if(i<0)return 0;
    phone_review_saved *s=&phone_review_nodes[i];
    if(s->node!=node||s->type!=rd64(node))return 0;
    /* The engine centres the row of the construction tabs one pass after the panel opens, whatever our sizes are: that is
     * the authored place from then on, also when it arrives between phone_review_restore and phone_review_save. */
    float to[2]={rdss(cpu->rdx),rdss(cpu->rdx+4)};
    if(s->follows&&(s->active||!phone_review_arrived(s))&&!phone_review_same(s->before,to[0],to[1])&&!phone_review_replayed(s,0,to[0],to[1])){
        uint64_t moved;memcpy(&moved,to,8);atomic_store(&s->moved,~moved);
    }
    if(!s->active||applied_scale<=100)return 0;
    if((!(s->pin&0xc0)&&!(phone_review_mask()&0x20))||(!event_mask&&!s->pin))return 0;
    uint64_t input=cpu->rdx;float position[4];
    memcpy(position,(void*)(uintptr_t)input,16);
    if(event_mask){
        uint64_t root=rd64(node+0x230);
        position[0]=rdss(root+0x100)*.5f-670*.56f;position[1]=rdss(root+0x104)*.5f-355*.56f;
    }else{
        /* Native animation and flow can publish authored positions after layout.
         * Recompute from the live pivot at consumption time, not the pivot read
         * before queued resizing (V4 title 609/-200, body 147/-195). */
        position[0]=s->left-rdss(node+0xd0)*s->pin_sx;
        position[1]=s->top-rdss(node+0xd4)*s->pin_sy;
    }
    cpu->rdx=(uintptr_t)position;original(cpu);if(cpu->rdx==(uintptr_t)position)cpu->rdx=input;
    return 1;
}
/* Fit measured ink in both dimensions, including UIText (intro captions). Scroll
 * paragraphs instead grow to the native measured height and invalidate their flow. */
static void phone_review_text(CPU *cpu,uint64_t node,float minimum,unsigned grow){
    uint64_t type=rd64(node);
    if((type!=GVA(0x141DED7D8)&&type!=GVA(0x141DAD740))||rd8(node+0x40e))return;
    phone_review_saved *s=phone_review_save(node);if(!s)return;
    float original=fminf(s->before[6],minimum),size=fmaxf(s->before[6],minimum),w=rdss(node+0x210),h=rdss(node+0x214);
    float wrap=rdss(node+0x37c),wrap_h=rdss(node+0x380);unsigned limit=rd8(node+0x384);
    if(grow){wrap=w;wrap_h=0;limit=1;}
    ui_row_rebuild(cpu,node,size,wrap,wrap_h,limit);
    while(size>original){
        float ink=rdss(node+0x4d0),height=rdss(node+0x4d4);
        if((!isfinite(ink)||ink<=w+.5f)&&(grow==1||!isfinite(height)||height<=h+.5f))break;
        size=fmaxf(original,size-.5f);ui_row_rebuild(cpu,node,size,wrap,wrap_h,limit);
    }
    if(grow==1){
        float measured=rdss(node+0x4d4);
        if(isfinite(measured)&&measured>0&&measured<1600){phone_review_size(cpu,node,w,ceilf(measured));ui_row_layout(cpu,rd64(node+0x230));}
    }
}
static unsigned phone_review_scope(const char *name,unsigned inherited){
    if(!name)return inherited;
    if(!strcmp(name,"EXT_TUTORIAL_SUMMARY_PANEL"))return 1;
    if(!strcmp(name,"EXT_ECONOMY_PANEL"))return 2;
    if(!strcmp(name,"EXT_DILEMMA_SMALL_PANEL"))return 3;
    if(!strcmp(name,"EXT_MESSAGE_PANEL")||!strcmp(name,"EXT_MESSAGE_CONFIRMATION_PANEL")||!strcmp(name,"EXT_MESSAGE_MILESTONE_PANEL"))return 4;
    if(!strcmp(name,"EXT_NEWSFLASH_NOTIFICATION_PANEL")||!strcmp(name,"EXT_NEWSFLASH_MILESTONE_NOTIFICATION_PANEL"))return 5;
    if(!strcmp(name,"EXT_RESOURCES_PANEL"))return 6;
    if(!strcmp(name,"EXT_DILEMMA_PANEL"))return 7;
    if(!strcmp(name,"EXT_NOTIFICATION_PANEL"))return 8;
    if(!strcmp(name,"EXT_SEQUENCE_MESSAGE_PANEL"))return 9;
    return inherited;
}
static void phone_review_center_ink(CPU *cpu,uint64_t node,float left,float top){
    float width=rdss(node+0x210),ink=rdss(node+0x4d0);
    /* V7 confirms these UIText layouts draw from their left edge. A centred
     * allocation/pivot does not centre the glyphs inside that allocation. */
    if(isfinite(ink)&&ink>0&&ink<=width+.5f)
        phone_review_box(cpu,node,left+fmaxf(0,(width-ink)*.5f),top,width,rdss(node+0x214),rdss(node+0xf0),rdss(node+0xf4));
}
/* All six economy pages share these header buttons, including the misspelled
 * efficency_column_text. Fit native measured ink, with a gutter on BOTH sides;
 * the generic phone font helper permits 2% overflow and has no divider gutter.
 * Translations may need a font below the authored size, so do not use its floor. */
static void phone_review_economy_header(CPU *cpu,uint64_t node,const char *name){
    uint64_t parent=rd64(node+0x230);
    const char *pn=parent?law_photo_name(parent):NULL;
    if(!pn||!strstr(pn,"_HEADER_BUTTON")||!strstr(name,"_column_text")
       ||(rd64(node)!=GVA(0x141DED7D8)&&rd64(node)!=GVA(0x141DAD740)))return;
    float w=rdss(parent+0x210)-16,h=rdss(node+0x214);
    float left=rdss(node+0xc0)+rdss(node+0xd0)*rdss(node+0xf0);
    if(left>=8&&left+rdss(node+0x210)<=w+8&&rdss(node+0x4d0)<=w
       &&rdss(node+0x4d4)<=h)return; /* retain the existing wrapped Workforce fit */
    if(!isfinite(w)||w<1||!phone_review_save(node))return;
    phone_review_box(cpu,node,8,0,w,h,1,1);
    float size=rdss(node+0x3a0);
    unsigned limit=!strcmp(name,"workforce_column_text")?1:0;
    ui_row_rebuild(cpu,node,size,w,0,limit);
    while(size>1){
        float ink=rdss(node+0x4d0),height=rdss(node+0x4d4);
        if(isfinite(ink)&&isfinite(height)&&ink<=w&&height<=h)break;
        size=fmaxf(1,size-.25f);ui_row_rebuild(cpu,node,size,w,0,limit);
    }
}
#include "mobile_phone_ui200_a.inc"
#include "mobile_phone_construction.inc"
static void phone_review_walk(CPU *cpu,uint64_t node,unsigned scope,unsigned mask,unsigned depth,unsigned *budget){
    if(!phone_review_in_layout||depth>40||!*budget||!phone_review_node(node)
       ||((rd32(node+0x30)|rd32(node+0x1e0)|rd8(node+0x34))&2))return;
    --*budget;
    /* Unknown concrete types may own ordinary children, but get no recipe. */
    const char *name=phone_review_widget(node)?law_photo_name(node):NULL;scope=phone_review_scope(name,scope);
    if(name&&scope==1){
        if((mask&4)&&!strcmp(name,"DESCRIPTION_SCROLL_PANE")&&rd64(node)==GVA(0x141DA74C8)){
            phone_review_saved *s=phone_review_save(node);
            if(s&&!(rd32(node+0x1e0)&0x04000000)){
                s->clip_added=1;call_value(cpu,UINT64_C(0x140EC0F60),node,0x04000000);
            }
        }
        if((mask&2)&&!strcmp(name,"TEXT")&&law_photo_ancestor(node,"SUMMARY_ROW")){
            phone_review_rect(cpu,node,-5,8,225,58);phone_review_text(cpu,node,24,2);
        }
        if(mask&2){
            if(!strcmp(name,"Close TXT"))phone_review_text(cpu,node,25,0);
            if(!strcmp(name,"TEXT")&&law_photo_ancestor(node,"COLUMN_HEADER"))phone_review_text(cpu,node,28,0);
            if(!strcmp(name,"DESCRIPTION_TITLE")){
                phone_review_rect(cpu,node,42,34,960,40);phone_review_text(cpu,node,34,0);
            }
            if(!strcmp(name,"disable_tutorial_text")){
                phone_review_rect(cpu,node,236,680,600,38);phone_review_text(cpu,node,22,0);
                phone_review_center_ink(cpu,node,236,680);
            }
            if(!strcmp(name,"bottom_decoration"))
                /* Include the mirrored flower's -104-unit top, not only the
                 * container's 52-unit height: all ink goes between page/footer. */
                phone_review_box(cpu,node,485.675f,661,600,52,.15f,.15f);
        }
        if((mask&4)&&law_photo_ancestor(node,"DESCRIPTION_SCROLL_PANE")){
            if(!strcmp(name,"CUSTOM_MOVEMENT")){
                unsigned changed=fabsf(rdss(node+0x104)-210)>.01f;
                phone_review_rect(cpu,node,rdss(node+0xc0),rdss(node+0xc4),720,210);
                if(changed)ui_row_layout(cpu,rd64(node+0x230));
            }
            if(law_photo_ancestor(node,"CUSTOM_MOVEMENT")){
                /* VIDEO is a native movie draw, not an ordinary clipped child.
                 * Fit both live video and its static alternate into the same
                 * 210-unit row after the measured paragraph (V3 body=252). */
                if(!strcmp(name,"VIDEO_PARENT")||!strcmp(name,"ADDITIONAL_PIC"))
                    phone_review_box(cpu,node,124,45,rdss(node+0x210),rdss(node+0x214),.5f,.5f);
                else if(!strcmp(name,"Frame_Tall"))phone_review_box(cpu,node,121,24,733,274,.65f,.65f);
                else if(!strcmp(name,"move")||!strcmp(name,"zoom")||!strcmp(name,"rotate")){
                    float x=!strcmp(name,"move")?148.67f:!strcmp(name,"zoom")?306:463.33f;
                    phone_review_rect(cpu,node,x,2,100,20);
                }
            }
            if(!strcmp(name,"DESCRIPTION_TEXT"))phone_review_text(cpu,node,36,1);
            else if(rd64(node)==GVA(0x141DED7D8))phone_review_text(cpu,node,21,0);
        }
    }
    if(name&&scope==2&&(mask&0x10)){
        if(!strcmp(name,"workforce_column_text")&&law_photo_ancestor(node,"WORKFORCE_HEADER_BUTTON")){
            phone_review_rect(cpu,node,8,0,64,38);
            /* UIText alignment uses its layout width (+37C), which remained 80
             * even when +100/+210 became 68. Fit real ink inside both widths. */
            ui_row_rebuild(cpu,node,rdss(node+0x3a0),64,0,0);phone_review_text(cpu,node,14,0);
            if(rdss(node+0x4d0)>64.5f)phone_review_text(cpu,node,14,2);
            phone_review_saved *s=phone_review_save(node);
            if(s&&!s->workforce_logged){
                s->workforce_logged=1;
                fprintf(stderr,"FP_PHONE_WORKFORCE id=%u font=%g ink=%g actual=%g wrap=%g column=%g left=%g\n",
                    rd32(node+0x1e4),rdss(node+0x3a0),rdss(node+0x4d0),rdss(node+0x100),rdss(node+0x37c),rdss(rd64(node+0x230)+0x100),rdss(node+0xc0));
            }
        }
        if(law_photo_ancestor(node,"SUMMARY_PANEL")){
            if(!strcmp(name,"RESOURCE_TAG")&&law_photo_ancestor(node,"GAIN_UPKEEP_LAYOUT")){
                phone_review_rect(cpu,node,-6,-14,150,30);phone_review_text(cpu,node,24,0);
            }else if(!strcmp(name,"INCOME_TEXT")||!strcmp(name,"UPKEEP_TEXT")){
                phone_review_rect(cpu,node,rdss(node+0xc0),rdss(node+0xc4),220,30);phone_review_text(cpu,node,20,0);
            }else if(!strcmp(name,"CUSTOM_COUNT_TEXT")&&law_photo_ancestor(node,"COAL_CONSUMPTION_LAYOUT")){
                phone_review_rect(cpu,node,6,-33,283,39);phone_review_text(cpu,node,24,0);
            }else if(!strcmp(name,"line")&&law_photo_ancestor(node,"COAL_CONSUMPTION_LAYOUT")&&rdss(node+0x210)<2){
                /* Row pitch 56, row scale .75: join previous tick at y=13.
                 * First row starts at the balance-section elbow y=173. */
                uint64_t parent=rd64(node+0x230);const char *pn=law_photo_name(parent);
                float top=pn&&!strcmp(pn,"GENERATOR_CONSUMPTION_ELEMENT")?(173-220)/.75f:13-56/.75f;
                phone_review_rect(cpu,node,-13,top,1,13-top+1);
            }else if(!strcmp(name,"lasting_coal_tag")){
                phone_review_rect(cpu,node,-20,-22,160,26);phone_review_text(cpu,node,22,0);
            }else if(!strcmp(name,"DURATION_TEXT")){
                phone_review_rect(cpu,node,-20,7,160,26);phone_review_text(cpu,node,22,0);
            }else phone_review_text(cpu,node,24,0);
        }
    }
    if(name&&scope==2&&phone_ui_fix(0x20u))phone_review_economy_header(cpu,node,name);
    if(name&&scope==3&&(mask&0x20)){
        if(!strcmp(name,"SFX_MASK")&&small_event_mask(node)){
            /* Original art coordinates: composition x=240..1100, y=110..600.
             * One .56 transform, centred in the 640x360 phone canvas. */
            uint64_t root=rd64(node+0x230);
            phone_review_box(cpu,node,rdss(root+0x100)*.5f-670*.56f,rdss(root+0x104)*.5f-355*.56f,0,0,.56f,.56f);
        }else if(!strcmp(name,"SPLOTCH_BG")){
            /* The authored ink splotch is also the alpha mask of the MAIN text group: move it under the column. */
            if(dilemma_variant()&0x10)phone_review_box(cpu,node,dilemma_ink[0],dilemma_ink[1],1600,1600,dilemma_ink[2],dilemma_ink[2]);
        }else if(!strcmp(name,"under_text_darken_texture")){if(dilemma_variant()&4)phone_review_rect(cpu,node,dilemma_darken[0],dilemma_darken[1],dilemma_darken[2],dilemma_darken[3]);}
        else if(!strcmp(name,"foreground_image_anim")){
            if(dilemma_variant()&2){
                uint64_t root=law_photo_ancestor(node,"EXT_DILEMMA_SMALL_PANEL");
                phone_review_box(cpu,node,rdss(root+0x100)*.5f+dilemma_art[0],rdss(root+0x104)*.5f+dilemma_art[1],800,800,dilemma_art[2],dilemma_art[2]);
            }
        }else if(!(dilemma_variant()&1)){
            /* Authored boxes: only the readable fonts grow, fitted back into each box. */
            if(!strcmp(name,"TITLE_TEXT"))phone_review_text(cpu,node,34,2);
            else if(!strcmp(name,"ARC_SUBTITLE_TEXT"))phone_review_text(cpu,node,22,2);
            else if(!strcmp(name,"DESCRIPTION_TEXT"))phone_review_text(cpu,node,23,2);
            else if(!strcmp(name,"TEXT")&&law_photo_ancestor(node,"CHOICE"))phone_review_text(cpu,node,18,0);
        }else if(!strcmp(name,"TITLE_TEXT")){
            phone_review_box(cpu,node,295,170,400,72,1,1);phone_review_text(cpu,node,34,2);
            phone_review_center_ink(cpu,node,295,170);
        }else if(!strcmp(name,"ARC_SUBTITLE_TEXT")){
            phone_review_box(cpu,node,295,130,400,32,1,1);phone_review_text(cpu,node,22,2);
            phone_review_center_ink(cpu,node,295,130);
        }else if(!strcmp(name,"arc_title_ornament_move_contrainer")){
            phone_review_box(cpu,node,437.2f,238.5f,64,64,.1f,.1f);
        }else if(!strcmp(name,"Line")||!strcmp(name,"doted_line_Title")){
            uint64_t parent=rd64(node+0x230);const char *pn=parent?law_photo_name(parent):NULL;
            phone_review_saved *s=pn&&!strcmp(pn,"MAIN")?phone_review_save(node):NULL;
            if(s)phone_review_box(cpu,node,495+(s->before[0]-578)*.1f,250+(s->before[1]-177)*.1f,
                s->before[4],s->before[5],s->before[2]*.1f,s->before[3]*.1f);
        }else if(!strcmp(name,"DESCRIPTION_LAYOUT")){
            phone_review_box(cpu,node,300,270,390,200,1,1);
        }else if(!strcmp(name,"DESCRIPTION_TEXT")){
            phone_review_box(cpu,node,0,0,390,200,1,1);phone_review_text(cpu,node,23,2);
        }else if(!strcmp(name,"CHOICES")){
            phone_review_box(cpu,node,360,510,320,rdss(node+0x214),1,1);
        }else if(!strcmp(name,"TEXT")&&law_photo_ancestor(node,"CHOICE"))phone_review_text(cpu,node,18,0);
        else if(!strcmp(name,"CHOICE_DESCRIPTION"))phone_review_box(cpu,node,300,475,400,30,1,1);
    }
    if(name&&scope==4&&(mask&0x20)){
        if(!strcmp(name,"MESSAGE_TEXT")&&law_photo_ancestor(node,"SCROLL_PANE"))phone_review_text(cpu,node,25,1);
        else if(!strcmp(name,"TITLE_TEXT"))phone_review_text(cpu,node,38,0);
        else if(!strcmp(name,"TEXT")&&law_photo_ancestor(node,"CLOSE_BUTTON"))phone_review_text(cpu,node,18,0);
    }
    if(name&&scope==5&&(mask&0x20)){
        if(!strcmp(name,"NOTIFICATION_TEXT"))phone_review_text(cpu,node,19,0);
        if(!strcmp(name,"TITLE_TEXT"))phone_review_text(cpu,node,20,0);
    }
    if(name&&scope==6&&(mask&0x40)){
        if(!strcmp(name,"TEXT_TIME")||!strcmp(name,"TEXT_WORKTIME")||!strcmp(name,"TEXT_DATE"))phone_review_text(cpu,node,14,0);
        else if(!strcmp(name,"DAY_NUMBER_TEXT"))phone_review_text(cpu,node,16,0);
        else if(!strcmp(name,"DAY_TEXT")&&law_photo_ancestor(node,"DAY_CELL"))phone_review_text(cpu,node,14,0);
    }
    if(name&&scope==7&&(mask&1)&&!strcmp(name,"DESCRIPTION_TEXT")){
        /* dilemma_column has independently grown this node (1.376 in V2).
         * Own its final scale as well as its box: title ends at canvas y112,
         * choices start at y251. Keep the body inside the dark left art. */
        phone_review_box(cpu,node,200,250,320,230,1,1);phone_review_text(cpu,node,22,2);
    }
    if(name&&scope==8&&(mask&8)&&!strcmp(name,"TEXT")&&law_photo_ancestor(node,"TUTORIAL_NOTIFICATION"))phone_review_text(cpu,node,24,0);
    if(name&&scope==8&&phone_review_warning_open&&!strcmp(name,"TUTORIAL_NOTIFICATION_PANEL")){
        phone_review_saved *s=phone_review_save(node);
        if(s&&!(rd32(node+0x1e0)&2)){s->hidden_added=1;call_value(cpu,UINT64_C(0x140EC0F60),node,2);}
    }
    if(name&&scope==9&&(mask&0x20)&&!strcmp(name,"MESSAGE_TEXT"))phone_review_text(cpu,node,54,0);
    phone_a_node(cpu,node,name);
    phone_b_node(cpu,node,name);
    phone_construction_node(cpu,node,name);
    unsigned count=0;
    for(uint64_t child=rd64(node+0x220);child&&count++<512&&*budget;){
        if(!phone_review_node(child)||rd64(child+0x230)!=node)break;
        uint64_t next=rd64(child+0x240);phone_review_walk(cpu,child,scope,mask,depth+1,budget);child=next;
    }
    int i=phone_review_find(node);
    if(i>=0&&phone_review_nodes[i].active){
        phone_review_saved *s=&phone_review_nodes[i];unsigned fields=phone_review_fields(node);
        for(unsigned j=0;j<fields;++j)s->after[j]=rdss(node+phone_review_offsets[j]);
        if(fields==9)s->after_limit=rd8(node+0x384);
    }
}
static unsigned phone_review_modal_scan(uint64_t node,unsigned mask,unsigned depth,unsigned *budget){
    if(depth>40||!*budget||!phone_review_node(node)
       ||((rd32(node+0x30)|rd32(node+0x1e0)|rd8(node+0x34))&2))return 0;
    --*budget;
    const char *name=phone_review_widget(node)?law_photo_name(node):NULL;
    if(name){
        if((mask&0x20)&&(!strcmp(name,"EXT_DILEMMA_SMALL_PANEL")||!strncmp(name,"EXT_MESSAGE_",12)))return 1;
        /* Newsflashes are nonmodal: their enlarged banner is laid out clear of the HUD. */
        if((mask&8)&&!strcmp(name,"EXT_SEQUENCE_MESSAGE_PANEL"))return 1;
    }
    unsigned count=0;
    for(uint64_t c=rd64(node+0x220);c&&count++<512&&*budget;){
        if(!phone_review_node(c)||rd64(c+0x230)!=node)break;
        uint64_t next=rd64(c+0x240);if(phone_review_modal_scan(c,mask,depth+1,budget))return 1;c=next;
    }
    return 0;
}
static void phone_review_apply(CPU *cpu,uint64_t screen,unsigned late){
    if(!phone_review_in_layout||!phone_review_screen_ready(screen))return;
    if(applied_scale<=100){
        if(!late&&fp_port_setting_get(FP_SETTING_UI_SCALE)>=200){unsigned b=24000;phone_a_late=0;phone_b_menu(cpu,screen,0,&b);}
        return;
    }
    unsigned mask=phone_review_mask(),find_budget=50000;
    phone_a_late=late;
    /* ui_find_named visits inactive templates too. In the real 40k-node tree
     * its 24k budget expired before reaching the warning near the end. */
    phone_review_warning_open=phone_review_modal_scan(screen,mask,0,&find_budget);
    /* Native EC7240 consumes text/layout during its update, so all readability
     * recipes must already be active before it starts. The late pass repairs
     * modal positions written by that update; it does not rebuild HUD/tutorial
     * fonts a second time. Modal scanning still uses the full enabled mask. */
    unsigned budget=24000;phone_review_walk(cpu,screen,0,late?(mask&0x20):mask,0,&budget);
}
static int phone_review_template(CPU *cpu,void (*original)(CPU*)){
    uint64_t node=cpu->rcx;
    if(applied_scale>100&&phone_review_widget(node)&&law_photo_ancestor(node,"EXT_DILEMMA_EXPEDITION_PANEL")){
        const char *name=law_photo_name(node);
        unsigned second=law_photo_ancestor(node,"DILEMMA_SECOND_SCREEN")!=0;
        if(name&&!strcmp(name,"SFX_MASK")&&!law_photo_ancestor(node,"background")
           &&phone_ui_fix(second?PHONE_A_U21:PHONE_A_U20)){
            /* The ink is a perspective camera, independent of its 2D node.
             * Grow its painted coverage without changing text or choices. */
            unsigned perspective=rd8(node+0x385),offset=perspective?0x378:0x37c;
            float value=rdss(node+offset);
            if(isfinite(value)&&value>0&&(!perspective||value<179)){
                float factor=1.65f;
                wrss(node+offset,perspective?atanf(tanf(value*(3.141592654f/360))/factor)*(360/3.141592654f):value*factor);
                original(cpu);wrss(node+offset,value);return 1;
            }
        }
    }
    if(applied_scale<=100||!(phone_review_mask()&1)||!phone_review_widget(node)||!law_photo_ancestor(node,"EXT_DILEMMA_PANEL"))return 0;
    /* The full story root already cancels the 2x phone canvas with its .5 fit.
     * Its nested .5 ink mask is authored, not a second mobile scale. Applying
     * the generic cumulative factor again changes that mask's FOV (75->113)
     * and can misproject animated ink over the title/action. Keep its camera. */
    original(cpu);return 1;
}
