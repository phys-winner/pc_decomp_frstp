/* A long session: at every tab change the engine deletes the widgets of the tab and builds new ones, also at the
 * addresses of the deleted ones. New widgets must be enlarged like the first ones for ever, widgets that live on, on a
 * screen or taken off it for a while, must keep what was authored for them: the engine keeps the rows of a UITable
 * (14109A4A0, 141099F90) and the cards of the social comments (141A55730, 141A54BC0) to use them again. A deleted widget
 * is filled with 0xdd: reading it crashes or gives a wrong number. Built together with mobile_controls_fixture.c (its main is renamed), which
 * provides the guest side with the engine's weak handles. */
#include UI_TABLES_PRODUCTION
#include <assert.h>

extern unsigned scale,guest_handles;
extern uint64_t test_milliseconds;
void guest_destroy(uint64_t node,size_t size);
enum{TRACKERS=600,NAMES=40,ROUNDS=400,BYTES=0x600};
static const uint64_t box=UINT64_C(0x141D78A60),text=UINT64_C(0x141DED7D8),pane=UINT64_C(0x141DA74C8);
static uint32_t next_id=900000;
static uint64_t unused[12*NAMES];static unsigned unused_count;
static uint64_t make(uint64_t type,const char *name,uint64_t parent,float x,float y,float w,float h){
    uint64_t n;if(unused_count>4*NAMES){n=unused[0];memmove(unused,unused+1,--unused_count*sizeof(*unused));memset((void*)(uintptr_t)n,0,BYTES);}
    else n=(uintptr_t)calloc(1,BYTES);
    wr64(n,GVA(type));wr32(n+0x1e4,++next_id);wr64(n+0x1d8,(uintptr_t)name);wr64(n+0x230,parent);wr32(n+0x270,9);
    if(parent){uint64_t *link=(uint64_t*)(uintptr_t)(parent+0x220);while(*link)link=(uint64_t*)(uintptr_t)(*link+0x240);*link=n;}
    wrss(n+0xc0,x);wrss(n+0xc4,y);wrss(n+0xf0,1);wrss(n+0xf4,1);wrss(n+0x12c,1);wrss(n+0x100,w);wrss(n+0x104,h);wrss(n+0x210,w);wrss(n+0x214,h);
    if(type==text){wrss(n+0x3a0,12);wrss(n+0x37c,w);wrss(n+0x380,h);wrss(n+0x4d0,w*.5f);wrss(n+0x4d4,h*.5f);wr64(n+0x3e8,1);}
    return n;
}
static void destroy(uint64_t n){assert(unused_count<sizeof(unused)/sizeof(*unused));guest_destroy(n,BYTES);unused[unused_count++]=n;}
static void detach(uint64_t n){
    uint64_t *link=(uint64_t*)(uintptr_t)(rd64(n+0x230)+0x220);while(*link!=n)link=(uint64_t*)(uintptr_t)(*link+0x240);
    *link=rd64(n+0x240);wr64(n+0x240,0);wr64(n+0x230,0);
}
static void attach(uint64_t n,uint64_t parent){
    uint64_t *link=(uint64_t*)(uintptr_t)(parent+0x220);while(*link)link=(uint64_t*)(uintptr_t)(*link+0x240);*link=n;wr64(n+0x230,parent);
}
static uint64_t screen,canvas,goals,tutorial,plates[NAMES],names[NAMES],labels[NAMES],titles[NAMES],tiers[2];
static void tab(void){
    for(unsigned i=0;i<NAMES;++i){
        plates[i]=make(box,"DESCRIPTION",canvas,60.f+160*(i%4),40.f+150*(i/4),120,30);names[i]=make(text,"TECH_NAME",plates[i],0,0,115,24);
        labels[i]=make(text,"LABEL",goals,0,0,115,24);wrss(labels[i]+0x3a0,8);
        titles[i]=make(text,"DESCRIPTION_TITLE",tutorial,0,0,400,20);
    }
    for(unsigned i=0;i<2;++i)tiers[i]=make(pane,"TECHTREE",goals,0,0,900,500);
}
static void leave(void){
    /* The engine unlinks, then deletes. */
    for(unsigned i=0;i<NAMES;++i){detach(plates[i]);destroy(names[i]);destroy(plates[i]);detach(labels[i]);destroy(labels[i]);detach(titles[i]);destroy(titles[i]);}
    for(unsigned i=0;i<2;++i){detach(tiers[i]);destroy(tiers[i]);}
}
static void pass(CPU *cpu,unsigned times){
    while(times--){CPU c=*cpu;c.rcx=screen;fp_mobile_ui_before(&c);c.rcx=screen;fp_mobile_ui_after(&c,screen);}
}
/* What was authored for a row of the residents list and for a comment: place, scale, size, font and wrap. */
static const unsigned authored[]={0xc0,0xc4,0xf0,0xf4,0x210,0x214,0x3a0,0x37c,0x380};
enum{AUTHORED=sizeof(authored)/sizeof(*authored)};
typedef struct {uint64_t parent,node,parts[3];float before[3][AUTHORED];} pooled;
static void pooled_note(pooled *p){for(unsigned i=0;i<3;++i)for(unsigned j=0;j<AUTHORED;++j)p->before[i][j]=rdss(p->parts[i]+authored[j]);}
static unsigned pooled_differ(const pooled *p){
    unsigned n=0;for(unsigned i=0;i<3;++i)for(unsigned j=0;j<AUTHORED;++j)n+=fabsf(p->before[i][j]-rdss(p->parts[i]+authored[j]))>.01f;
    return n;
}
static pooled pooled_row(uint64_t rows){
    pooled p={rows,make(box,"row",rows,0,0,311,26)};p.parts[0]=p.node;
    p.parts[1]=make(text,"",p.node,0,0,115,26);p.parts[2]=make(text,"",p.node,200,0,60,26);
    wrss(p.parts[1]+0x3a0,10);wrss(p.parts[2]+0x3a0,10);pooled_note(&p);return p;
}
static pooled pooled_card(uint64_t cards){
    pooled p={cards,make(box,"COMMENT_PANEL",cards,900,500,300,70)};p.parts[0]=p.node;
    p.parts[1]=make(text,"TEXT_NAME",p.node,60,5,180,16);p.parts[2]=make(text,"TEXT_COMMENT",p.node,60,24,220,40);
    pooled_note(&p);return p;
}
/* The recipes remember a widget from inside a pass. */
static void inside(CPU *cpu){
#ifdef UI_TABLE
    ui_table_cpu=cpu;
#else
    (void)cpu;
#endif
}
int main(void){
    static _Alignas(16) unsigned char stack[65536];
    unsigned char *image=calloc(1,0x4539000);assert(image);g_image_delta=(intptr_t)image-UINT64_C(0x140000000);
    CPU value={.rsp=(uintptr_t)stack+sizeof(stack)-32},*cpu=&value;
    wrss(GVA(0x142980E60),1280);wrss(GVA(0x142980E64),720);
    atomic_store(&saved_controller,(uintptr_t)calloc(1,0x1000)); /* the HUD scale applies only in a city */
    screen=make(UINT64_C(0x141D7B0B0),"",0,0,0,1280,720);
    uint64_t panel=make(box,"EXT_TECHNOLOGY_PANEL",make(box,"FRAME",screen,0,0,1280,720),320,180,640,360),ani=make(box,"ANI",panel,0,0,1280,720);
    uint64_t parent=make(box,"TECHTREE_PARENT",ani,10,60,1200,600),tech=make(pane,"TECHTREE",parent,110,60,1000,500);
    /* Two for every building and every place of the map. */
    uint64_t trackers=make(box,"UnsortedTrackerRoot",screen,0,0,0,0);
    for(unsigned i=0;i<TRACKERS;++i)make(UINT64_C(0x141DE0A48),"WrapperLayoutFree",trackers,0,0,0,0);
    goals=make(box,"SPARE",screen,0,0,10,10);canvas=make(box,"CANVAS_CONTENT_PANEL",tech,0,0,1112,700);
    /* Two names live as long as the panel; one of them is taken off the screen for a while. */
    uint64_t living=make(text,"TECH_NAME",make(box,"DESCRIPTION",canvas,0,0,120,30),0,0,115,24);
    uint64_t away_plate=make(box,"DESCRIPTION",canvas,0,0,120,30),away=make(text,"TECH_NAME",away_plate,0,0,115,24);
    /* A panel that a recipe has scaled by 1.5, on the screen and off it. */
    uint64_t scaled[2]={make(box,"SCALED",screen,0,0,300,200),make(box,"SCALED",0,0,0,300,200)};
    mobile_layout *base[2];
    tutorial=make(box,"EXT_TUTORIAL_SUMMARY_PANEL",screen,0,0,1000,700);
    /* Of every pool one that stays and one that is taken off and comes back. */
    uint64_t residents=make(UINT64_C(0x141DE15E0),"TABLE",make(box,"EXT_RESIDENTS_DETAILS",screen,0,0,331,200),0,0,311,136);
    uint64_t rows=make(pane,"",make(box,"",residents,0,0,311,136),0,33,311,100);
    uint64_t cards=make(box,"FRAME",make(box,"EXT_SOCIAL_COMMENTS_PANEL",screen,0,0,1280,720),0,0,1280,720);
    pooled pools[4]={pooled_row(rows),pooled_row(rows),pooled_card(cards),pooled_card(cards)};
    inside(cpu);for(unsigned i=0;i<2;++i){base[i]=remember_layout(scaled[i]);wrss(scaled[i]+0xf0,1.5f);wrss(scaled[i]+0xf4,1.5f);}inside(NULL);
    scale=200;tab();pass(cpu,6);
    float first=rdss(names[0]+0x3a0),living_font=rdss(living+0x3a0),width=rdss(names[0]+0x210);
    unsigned small=0,wrong=0,refused=0,most=0,handles=0,readable=0,changed[4],pool[4];
    for(unsigned i=0;i<4;++i)changed[i]=pooled_differ(&pools[i]);
    for(unsigned round=0;round<ROUNDS;++round){
        leave();
        if(round==40){detach(away_plate);detach(pools[1].node);detach(pools[3].node);}
        if(round==ROUNDS-40){attach(away_plate,canvas);attach(pools[1].node,rows);attach(pools[3].node,cards);}
        tab();pass(cpu,2);
        for(unsigned i=0;i<NAMES;++i){readable+=rdss(titles[i]+0x3a0)>33.9f;small+=rdss(names[i]+0x3a0)<first-.01f;wrong+=fabsf(rdss(names[i]+0x210)-width)>.01f;}
        /* The same through the functions of the recipes, for the other tables. */
        inside(cpu);
        for(unsigned i=0;i<NAMES;++i){
            refused+=!remember_layout(plates[i])||!remember_layout(names[i]);
            phone_text_size(cpu,labels[i],11);small+=rdss(labels[i]+0x3a0)<10.9f;
            selection_phone_font(cpu,labels[i],15,SELECTION_FIX_Q31,0);small+=rdss(labels[i]+0x3a0)<14.9f;
            refused+=!selection_flow_child_base(plates[i],canvas);
        }
        for(unsigned i=0;i<2;++i){
            refused+=!technology_remember(tiers[i])||!selection_flow_base(plates[i],names[i]);
            mobile_decoration_visible(cpu,tiers[i],0);refused+=!(rd32(tiers[i]+0x1e0)&2);
        }
        inside(NULL);
        wrong+=remember_layout(scaled[0])!=base[0]||remember_layout(scaled[1])!=base[1]||base[0]->sx!=1||base[1]->sx!=1||base[1]->node!=scaled[1];
        if(guest_handles>handles)handles=guest_handles;
#ifdef UI_TABLE
        for(unsigned n=0;n<sizeof(ui_tables)/sizeof(*ui_tables);++n){unsigned share=100*ui_tables[n]->count/ui_tables[n]->capacity;if(share>most)most=share;}
#endif
    }
    float kept=rdss(living+0x3a0),returned=rdss(away+0x3a0);
    /* Everything off: the authored size comes back. */
    _putenv_s("debug.fp.ui_rows","none");test_milliseconds+=5000;scale=100;pass(cpu,6);
    for(unsigned i=0;i<4;++i)pool[i]=pooled_differ(&pools[i]);
    printf("{\"built\":%u,\"font\":%g,\"living\":%g,\"living_end\":%g,\"away_end\":%g,\"small\":%u,\"wrong\":%u,\"refused\":%u,\"restored\":[%g,%g,%g],\"most_percent\":%u,\"handles\":%u,\"readable\":%u,\"laws\":%u,\"pools_enlarged\":[%u,%u,%u,%u],\"pools_end\":[%u,%u,%u,%u]}\n",
        (ROUNDS+1)*NAMES,first,living_font,kept,returned,small,wrong,refused,rdss(names[0]+0x3a0),rdss(living+0x3a0),rdss(away+0x3a0),most,handles,readable,law_photo_registry.count,
        changed[0],changed[1],changed[2],changed[3],pool[0],pool[1],pool[2],pool[3]);
    return 0;
}
