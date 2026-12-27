/* Like ui_closed_fixture.c, but the setters answer late, as the engine's queue does: +0xc0, +0xf0, +0x100 and the pivot
 * are written after the pass (LAG passes later), and text is measured from its font and wrap. LAW: the law book instead of
 * the technology panel, whose recipe also runs while it is closed; there texts change while it is closed. */
#include UI_CLOSED_PRODUCTION
#include <assert.h>
extern unsigned scale;
void base_dispatch(CPU*,uint64_t);
enum{ENTRIES=12,MOST=256,ROUNDS=500};
typedef struct{uint64_t screen,panel,card,law,nodes[MOST];unsigned count;}tree;
static tree trees[2];
#ifndef LAG
#define LAG 0
#endif
static struct{uint64_t node,op;float v[4];unsigned at;}queue[60000];static unsigned queued,passes;
static unsigned ours(uint64_t n){uint32_t id=rd32(n+0x1e4);return id>=700000&&id<740000;}
static void apply(uint64_t node,uint64_t op,const float *v){
    if(op==UINT64_C(0x140f99fb0)){memcpy((void*)(uintptr_t)(node+0x100),v,16);if(rd64(node+0x1e8)){wrss(node+0xd0,-.5f*v[0]);wrss(node+0xd4,-.5f*v[1]);}}
    else if(op==UINT64_C(0x140ec46e0))memcpy((void*)(uintptr_t)(node+0xf0),v,16);
    else {static _Alignas(16) unsigned char stack[65536];_Alignas(16) float t[4];memcpy(t,v,16);CPU c={.rsp=(uintptr_t)stack+sizeof(stack)-512};c.rcx=node;c.rdx=(uintptr_t)t;base_dispatch(&c,UINT64_C(0x140f99f00));}
}
static void post(uint64_t node,uint64_t op,uint64_t v){
    assert(queued<60000);queue[queued].at=passes;queue[queued].node=node;queue[queued].op=op;memcpy(queue[queued].v,(void*)(uintptr_t)v,16);++queued;
}
static void flush_to(unsigned last){unsigned n=0;while(n<queued&&(int)(last-queue[n].at)>=0){apply(queue[n].node,queue[n].op,queue[n].v);++n;}
    memmove(queue,queue+n,(queued-n)*sizeof(*queue));queued-=n;}
static void measure(uint64_t n){
    float font=rdss(n+0x3a0),wrap=rdss(n+0x37c),em=3+(float)((rd64(n+0x3e8)*7+(rd32(n+0x1e4)%20000)*3)%11),ink=em*font*.55f;unsigned lines=1;
    if(rd8(n+0x384)&&wrap>0&&ink>wrap){lines=(unsigned)ceilf(ink/wrap);ink=wrap*.97f;}
    wrss(n+0x4d0,ink);wrss(n+0x4d4,font*1.1f*lines);
}
void dispatch(CPU *c,uint64_t target){
    if(c->rcx>0x10000&&target!=UINT64_C(0x1412f5d90)&&(target==UINT64_C(0x140ec4c70)||target==UINT64_C(0x140f99fb0)||target==UINT64_C(0x140ec46e0)
       ||target==UINT64_C(0x140ec3fd0)||target==UINT64_C(0x140fb3c50)||target==UINT64_C(0x140fb4090))&&ours(c->rcx)){
        uint64_t n=c->rcx;
        if(target==UINT64_C(0x140ec4c70)){memcpy((void*)(uintptr_t)(n+0x210),(void*)(uintptr_t)c->rdx,16);post(n,UINT64_C(0x140f99fb0),c->rdx);}
        else if(target==UINT64_C(0x140f99fb0)||target==UINT64_C(0x140ec46e0))post(n,target,c->rdx);
        else if(target==UINT64_C(0x140ec3fd0))post(n,UINT64_C(0x140f99f00),c->rdx);
        else if(target==UINT64_C(0x140fb3c50))wr8(n+0x40e,1);
        else {wr8(n+0x40e,0);measure(n);}
        return;
    }
    base_dispatch(c,target);
}
static uint64_t random_state=UINT64_C(0x9E3779B97F4A7C15);
static unsigned rnd(unsigned n){random_state^=random_state<<13;random_state^=random_state>>7;random_state^=random_state<<17;return (unsigned)((random_state>>33)%n);}
static uint64_t add(tree *t,uint64_t type,const char *name,uint64_t parent,float x,float y,float w,float h){
    static uint32_t next[2];uint32_t *id=&next[t-trees];
    uint64_t n=(uintptr_t)calloc(1,0x600);assert(n&&t->count<MOST);
    wr64(n,GVA(type));wr32(n+0x1e4,(t==trees?700000u:720000u)+(*id)++);wr64(n+0x1d8,(uintptr_t)name);wr64(n+0x230,parent);wr32(n+0x270,9);
    if(parent){uint64_t *link=(uint64_t*)(uintptr_t)(parent+0x220);while(*link)link=(uint64_t*)(uintptr_t)(*link+0x240);*link=n;}
    wrss(n+0xc0,x);wrss(n+0xc4,y);wrss(n+0xf0,1);wrss(n+0xf4,1);wrss(n+0x12c,1);wrss(n+0x100,w);wrss(n+0x104,h);wrss(n+0x210,w);wrss(n+0x214,h);
    if(type==UINT64_C(0x141DED7D8)){wrss(n+0x3a0,14);wrss(n+0x37c,w);wrss(n+0x380,h);wr64(n+0x3e8,1);measure(n);
        wr64(n+0x1e8,(uintptr_t)calloc(1,0x200));wrss(n+0xd0,-.5f*w);wrss(n+0xd4,-.5f*h);}
    t->nodes[t->count++]=n;return n;
}
static const uint64_t box=UINT64_C(0x141D78A60),text=UINT64_C(0x141DED7D8),pane=UINT64_C(0x141DA74C8);
static void build(tree *t){
    t->screen=add(t,UINT64_C(0x141D7B0B0),"",0,0,0,1280,720);
    uint64_t frame=add(t,box,"FRAME",t->screen,0,0,1280,720);
#ifdef LAW
    t->panel=add(t,box,"EXT_SOCIOTECH_PANEL",frame,640,360,1280,720);wrss(t->panel+0xd0,-640);wrss(t->panel+0xd4,-360);
    uint64_t anim=add(t,box,"ANIM",t->panel,0,0,1280,720),view=add(t,box,"TREE_VIEW",anim,0,0,1280,720),clip=add(t,box,"TreeClip",view,0,60,1280,600);
    uint64_t st=add(t,pane,"SOCIOTECHTREE",clip,0,0,900,600),cv=add(t,box,"CANVAS_CONTENT_PANEL",st,0,0,1100,900);
    for(unsigned i=0;i<ENTRIES;++i)add(t,text,"TECH_NAME",add(t,box,"TECH_ENTRY",cv,40.f+200*(i%4),40.f+150*(i/4),160,110),0,80,115,24);
    uint64_t info=add(t,box,"INFO_PANEL",view,800,60,440,560);t->card=info;
    add(t,text,"TITLE",info,10,10,300,30);add(t,text,"TECH_DESCRIPTION_TEXT",info,10,60,400,120);
    uint64_t lay=add(t,UINT64_C(0x141DE0A48),"EFFECTS_LAYOUT",info,10,200,400,200);
    for(unsigned i=0;i<4;++i)add(t,text,"TEXT",add(t,box,i&1?"POSITIVE_EFFECT_ENTRY":"NEGATIVE_EFFECT_ENTRY",lay,0,40.f*i,400,32),30,0,360,28);
#else
    t->panel=add(t,box,"EXT_TECHNOLOGY_PANEL",frame,320,180,640,360);
    uint64_t ani=add(t,box,"ANI",t->panel,0,0,1280,720),top=add(t,box,"top",ani,0,0,1280,60),parent=add(t,box,"TECHTREE_PARENT",ani,10,60,1200,600);
    add(t,box,"Background",ani,15,20,1250,583);
    add(t,text,"TITLE",top,600,10,200,30);add(t,box,"CLOSE_BUTTON",top,1100,10,140,40);add(t,box,"CITY_RESOURCES_LAYOUT",top,20,600,473,60);
    uint64_t row=add(t,box,"TABS_LAYOUT",parent,0,0,1200,40);
    for(unsigned i=0;i<4;++i){uint64_t tab=add(t,box,"TAB_BUTTON",row,300.f*i,0,290,40),clip=add(t,box,"clip",tab,0,0,290,40);add(t,text,"NAME_TEXT",clip,10,10,127,20);}
    uint64_t goals=add(t,pane,"GOAL_ENTRIES_SCROLL_PANE",parent,0,60,100,500),tech=add(t,pane,"TECHTREE",parent,110,60,1000,500);
    add(t,box,"HORIZONTAL_SCROLL_BAR",parent,110,560,900,23);add(t,box,"VERTICAL_SCROLL_BAR",parent,1110,60,500,23);
    for(unsigned i=0;i<5;++i){uint64_t g=add(t,box,"GOAL_ENTRY",goals,0,100.f*i,60,60),d=add(t,box,"DESCRIPTION",g,0,60,60,30);
        add(t,box,"bg",d,0,0,60,30);add(t,text,"TECH_NAME",d,0,0,60,24);}
    uint64_t canvas=add(t,box,"CANVAS_CONTENT_PANEL",tech,0,0,1112,700);
    for(unsigned i=0;i<ENTRIES;++i){
        uint64_t entry=add(t,box,"TECH_ENTRY",canvas,60.f+160*(i%4),40.f+150*(i/4),120,110);
        add(t,text,"TECH_NAME",add(t,box,"DESCRIPTION",entry,0,70,120,30),0,0,115,24);
    }
    uint64_t card=t->card=add(t,box,"DETAILS_WINDOW",parent,900,60,320,520),mainl=add(t,box,"MAIN_LAYOUT",card,0,0,320,520),info=add(t,box,"INFO_PANE_LAYOUT",mainl,0,100,320,303);
    add(t,text,"TECH_NAME",add(t,box,"title_panel",info,0,0,300,30),0,0,280,24);add(t,text,"TECH_DESCRIPTION",info,0,40,280,120);add(t,text,"COST_TIME",add(t,UINT64_C(0x141DE0A48),"COSTS_LAYOUT",info,0,200,280,60),0,0,100,20);
    uint64_t bottom=add(t,box,"bottom",ani,0,650,1280,60);add(t,text,"TOTAL_PROGRESS",bottom,900,10,200,30);add(t,text,"ALL_EMPLOYEES_TEXT",bottom,800,10,339,64);
#endif
}
static const unsigned compared[]={0xc0,0xc4,0xd0,0xd4,0xf0,0xf4,0x100,0x104,0x138,0x13c,0x1e0,0x210,0x214,0x37c,0x380,0x384,0x3a0};
static unsigned differ(void){
    unsigned count=0;
    for(unsigned i=0;i<trees[0].count;++i){
        unsigned hidden=0;for(uint64_t p=trees[0].nodes[i];p;p=rd64(p+0x230))hidden|=rd32(p+0x1e0)&2; /* not drawn, and walked again as soon as it is shown */
        if(hidden)continue;
        for(unsigned j=0;j<sizeof(compared)/sizeof(*compared);++j){
        uint32_t a=rd32(trees[0].nodes[i]+compared[j]),b=rd32(trees[1].nodes[i]+compared[j]);float x,y;memcpy(&x,&a,4);memcpy(&y,&b,4);
        if(a!=b&&!(compared[j]!=0x138&&compared[j]!=0x13c&&compared[j]!=0x1e0&&compared[j]!=0x384&&fabsf(x-y)<.02f)){
            ++count;
        }}}
    return count;
}
static void pass(CPU *cpu){
    ++passes;
    for(unsigned i=0;i<2;++i){
        ui_closed_mode=i;CPU c=*cpu;c.rcx=trees[i].screen;fp_mobile_ui_before(&c);c.rcx=trees[i].screen;fp_mobile_ui_after(&c,trees[i].screen);
    }
    flush_to(passes-LAG);
}
static void both(unsigned offset,unsigned set,unsigned clear){for(unsigned i=0;i<2;++i)wr32(trees[i].panel+offset,(rd32(trees[i].panel+offset)|set)&~clear);}
static void engine_change(unsigned all){
    static uint64_t string=1;++string;unsigned one=4+rnd(trees[0].count-4);
    if(!all)while(rd64(trees[0].nodes[one])!=GVA(text))one=4+rnd(trees[0].count-4);
    if(!rnd(6)){for(unsigned t=0;t<2;++t)wr32(trees[t].card+0x1e0,rd32(trees[t].card+0x1e0)^2);return;}
    for(unsigned i=4;i<trees[0].count;++i)for(unsigned t=0;t<2;++t){
        uint64_t n=trees[t].nodes[i];
        if(rd64(n)==GVA(text)&&(all||i==one)){wr64(n+0x3e8,string+(all?i:0));measure(n);
            if(all){wrss(n+0x3a0,14);measure(n);}} /* the engine builds the text anew with its own font */
    }
}
int main(void){
    static _Alignas(16) unsigned char stack[65536];
    unsigned char *image=calloc(1,0x4539000);assert(image);g_image_delta=(intptr_t)image-UINT64_C(0x140000000);
    CPU value={.rsp=(uintptr_t)stack+sizeof(stack)-32},*cpu=&value;
    wrss(GVA(0x142980E60),1280);wrss(GVA(0x142980E64),720);
    atomic_store(&saved_controller,(uintptr_t)calloc(1,0x1000));
    build(&trees[0]);build(&trees[1]);
    static const unsigned scales[]={100,125,150,200};
    unsigned opened=0,first=0,second=0,later=0,closing=0,skipped=0;
    scale=200;for(unsigned i=0;i<12;++i)pass(cpu);
    assert(!differ());
    for(unsigned round=0;round<ROUNDS;++round){
        both(0x270,0,1);
        for(unsigned i=0,n=rnd(24);i<n;++i){if(!rnd(3))engine_change(0);pass(cpu);closing+=differ()!=0;}
        both(0x30,2,0);
        for(unsigned i=0,n=rnd(40);i<n;++i){
#ifdef LAW
            if(!rnd(12))engine_change(0);
            if(!rnd(40))engine_change(1);
#endif
            if(!rnd(25))scale=scales[rnd(4)];
            pass(cpu);
            for(unsigned k=0;k<16;++k)if(ui_closed_panels[k].node==trees[1].panel&&ui_closed_panels[k].skip)++skipped;
        }
        if(!rnd(6))scale=scales[rnd(4)];
        if(!rnd(2))engine_change(1); /* the engine fills the panel anew when it opens */
        both(0x270,1,0);pass(cpu);if(LAG)flush_to(passes);both(0x30,0,2);++opened;first+=differ()!=0;
        pass(cpu);second+=differ()!=0;
        for(unsigned i=0,n=rnd(12);i<n;++i){if(!rnd(3))engine_change(0);pass(cpu);later+=differ()!=0;}
    }
    printf("{\"opened\":%u,\"first\":%u,\"second\":%u,\"later\":%u,\"closing\":%u,\"skipped\":%u}\n",opened,first,second,later,closing,skipped);return 0;
}
