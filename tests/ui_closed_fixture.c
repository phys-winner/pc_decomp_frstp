/* The technology panel closed with its animation: skipped by our walks, and laid out again before its first drawn frame.
 * Two equal panels get the same events; one is always laid out (debug.fp.ui_closed=0), the other one is skipped while it
 * is closed. Whenever they are drawn they must be equal. Built together with mobile_controls_fixture.c (its main is
 * renamed), which provides the guest side. */
#include UI_CLOSED_PRODUCTION
#include <assert.h>

extern unsigned scale;
enum{ENTRIES=12,MOST=128,ROUNDS=1500};
typedef struct{uint64_t screen,panel,nodes[MOST];unsigned count;}tree;
static tree trees[2];
static uint64_t random_state=UINT64_C(0x9E3779B97F4A7C15);
static unsigned rnd(unsigned n){random_state^=random_state<<13;random_state^=random_state>>7;random_state^=random_state<<17;return (unsigned)((random_state>>33)%n);}
static uint64_t add(tree *t,uint64_t type,const char *name,uint64_t parent,float x,float y,float w,float h){
    /* The guest side leaves the measured text size alone for these ids. */
    static uint32_t next[2];uint32_t *id=&next[t-trees];
    uint64_t n=(uintptr_t)calloc(1,0x600);assert(n&&t->count<MOST&&*id<100);
    wr64(n,GVA(type));wr32(n+0x1e4,(t==trees?112200u:116200u)+(*id)++);wr64(n+0x1d8,(uintptr_t)name);wr64(n+0x230,parent);wr32(n+0x270,9);
    if(parent){uint64_t *link=(uint64_t*)(uintptr_t)(parent+0x220);while(*link)link=(uint64_t*)(uintptr_t)(*link+0x240);*link=n;}
    wrss(n+0xc0,x);wrss(n+0xc4,y);wrss(n+0xf0,1);wrss(n+0xf4,1);wrss(n+0x12c,1);wrss(n+0x100,w);wrss(n+0x104,h);wrss(n+0x210,w);wrss(n+0x214,h);
    if(type==UINT64_C(0x141DED7D8)){wrss(n+0x3a0,14);wrss(n+0x37c,w);wrss(n+0x380,h);wrss(n+0x4d0,w*.8f);wrss(n+0x4d4,h);wr64(n+0x3e8,1);}
    t->nodes[t->count++]=n;return n;
}
static void build(tree *t){
    const uint64_t box=UINT64_C(0x141D78A60),text=UINT64_C(0x141DED7D8),pane=UINT64_C(0x141DA74C8);
    static const char *const tabs[]={"TAB_BUTTON","TAB_BUTTON","TAB_BUTTON","TAB_BUTTON"};
    t->screen=add(t,UINT64_C(0x141D7B0B0),"",0,0,0,1280,720);
    t->panel=add(t,box,"EXT_TECHNOLOGY_PANEL",add(t,box,"FRAME",t->screen,0,0,1280,720),320,180,640,360);
    uint64_t ani=add(t,box,"ANI",t->panel,0,0,1280,720),top=add(t,box,"top",ani,0,0,1280,60),parent=add(t,box,"TECHTREE_PARENT",ani,10,60,1200,600);
    add(t,box,"Background",ani,15,20,1250,583);
    add(t,text,"TITLE",top,600,10,200,30);add(t,box,"CLOSE_BUTTON",top,1100,10,140,40);add(t,box,"CITY_RESOURCES_LAYOUT",top,20,600,473,60);
    uint64_t row=add(t,box,"TABS_LAYOUT",parent,0,0,1200,40);
    for(unsigned i=0;i<4;++i){uint64_t tab=add(t,box,tabs[i],row,300.f*i,0,290,40),clip=add(t,box,"clip",tab,0,0,290,40);add(t,text,"NAME_TEXT",clip,10,10,127,20);}
    uint64_t goals=add(t,pane,"GOAL_ENTRIES_SCROLL_PANE",parent,0,60,100,500),tech=add(t,pane,"TECHTREE",parent,110,60,1000,500);
    for(unsigned i=0;i<3;++i)add(t,box,"GOAL_ENTRY",goals,0,100.f*i,60,60);
    uint64_t canvas=add(t,box,"CANVAS_CONTENT_PANEL",tech,0,0,1112,700);
    for(unsigned i=0;i<ENTRIES;++i){
        uint64_t entry=add(t,box,"CUSTOM",canvas,60.f+160*(i%4),40.f+150*(i/4),120,110);
        add(t,text,"TECH_NAME",add(t,box,"PLATE",entry,0,70,120,30),0,0,115,24);
    }
    uint64_t bottom=add(t,box,"bottom",ani,0,650,1280,60);add(t,text,"TOTAL_PROGRESS",bottom,900,10,200,30);add(t,text,"ALL_EMPLOYEES_TEXT",bottom,800,10,339,64);
}
static const unsigned compared[]={0xc0,0xc4,0xd0,0xd4,0xf0,0xf4,0x100,0x104,0x138,0x13c,0x1e0,0x210,0x214,0x37c,0x380,0x384,0x3a0};
static unsigned differ(void){
    unsigned count=0;
    for(unsigned i=0;i<trees[0].count;++i)for(unsigned j=0;j<sizeof(compared)/sizeof(*compared);++j)
        if(rd32(trees[0].nodes[i]+compared[j])!=rd32(trees[1].nodes[i]+compared[j])){
            if(!count)fprintf(stderr,"differ %s +%x %g %g\n",(char*)(uintptr_t)rd64(trees[0].nodes[i]+0x1d8),compared[j],
                rdss(trees[0].nodes[i]+compared[j]),rdss(trees[1].nodes[i]+compared[j]));
            ++count;
        }
    return count;
}
static void pass(CPU *cpu){
    for(unsigned i=0;i<2;++i){
        ui_closed_mode=i;CPU c=*cpu;c.rcx=trees[i].screen;fp_mobile_ui_before(&c);c.rcx=trees[i].screen;fp_mobile_ui_after(&c,trees[i].screen);
    }
}
static void both(unsigned offset,unsigned set,unsigned clear){for(unsigned i=0;i<2;++i)wr32(trees[i].panel+offset,(rd32(trees[i].panel+offset)|set)&~clear);}
/* What the engine does on its own: a new text, a new place, size or scale of a widget inside the panel. */
static void engine_change(unsigned all){
    static uint64_t string=1;++string;unsigned one=4+rnd(trees[0].count-4),kind=rnd(3);float value=(float)rnd(60);
    for(unsigned i=4;i<trees[0].count;++i)for(unsigned t=0;t<2;++t){
        uint64_t n=trees[t].nodes[i];
        if(rd64(n)==GVA(0x141DED7D8)&&(all||i==one)){wr64(n+0x3e8,string);wrss(n+0x4d0,30+value+(float)(i%7)*9);}
        else if(!all&&i==one){
            if(kind==0){wrss(n+0xc0,value);wrss(n+0xc4,value*2);}
            else if(kind==1){wrss(n+0xf0,1);wrss(n+0xf4,1);}
            else {wrss(n+0x210,100+value);wrss(n+0x100,100+value);}
        }
    }
}
int main(void){
    static _Alignas(16) unsigned char stack[65536];
    unsigned char *image=calloc(1,0x4539000);assert(image);g_image_delta=(intptr_t)image-UINT64_C(0x140000000);
    CPU value={.rsp=(uintptr_t)stack+sizeof(stack)-32},*cpu=&value;
    wrss(GVA(0x142980E60),1280);wrss(GVA(0x142980E64),720);
    atomic_store(&saved_controller,(uintptr_t)calloc(1,0x1000)); /* the HUD scale applies only in a city */
    build(&trees[0]);build(&trees[1]);assert(trees[0].count==trees[1].count);
    unsigned opened=0,skipped=0,closing=0,changed=0,wrong=0,first=0,touched=0,kept=0;
    static const unsigned scales[]={100,125,150,200};
    scale=200;for(unsigned i=0;i<12;++i)pass(cpu);
    assert(!differ());
    for(unsigned round=0;round<ROUNDS;++round){
        /* Close: +0x270 at once, the engine's queue sets +0x30 when the animation has ended. */
        both(0x270,0,1);
        for(unsigned i=0,n=rnd(24);i<n;++i){if(!rnd(3))engine_change(0);pass(cpu);++closing;wrong+=differ()!=0;}
        both(0x30,2,0);
        for(unsigned i=0,n=rnd(30);i<n;++i){
            if(!rnd(12)){engine_change(0);++changed;}
            if(!rnd(40)){engine_change(1);++changed;}
            if(!rnd(25)){scale=scales[rnd(4)];++changed;}
            pass(cpu);
        }
        /* Settled: neither walk may write to the closed panel, and the old way does. */
        if(!(round%10)){
            for(unsigned i=0;i<12;++i)pass(cpu);
            static float before[2][MOST][2];unsigned moved[2]={0};
            for(unsigned t=0;t<2;++t)for(unsigned i=3;i<trees[t].count;++i){uint64_t n=trees[t].nodes[i];
                for(unsigned k=0;k<2;++k){before[t][i][k]=rdss(n+0xc0+4*k);wrss(n+0xc0+4*k,before[t][i][k]+37);}}
            pass(cpu);
            for(unsigned t=0;t<2;++t)for(unsigned i=3;i<trees[t].count;++i){uint64_t n=trees[t].nodes[i];
                for(unsigned k=0;k<2;++k){moved[t]+=rdss(n+0xc0+4*k)!=before[t][i][k]+37;wrss(n+0xc0+4*k,before[t][i][k]);}}
            ++kept;touched+=moved[0]>0;skipped+=!moved[1];
        }
        if(!rnd(6)){scale=scales[rnd(4)];++changed;} /* right before it opens */
        /* Open: +0x270 first, our pass, then the queue clears +0x30 and the frame is drawn. */
        both(0x270,1,0);pass(cpu);both(0x30,0,2);++opened;
        unsigned bad=differ()!=0;first+=bad;
        for(unsigned i=0,n=rnd(5);i<n;++i){if(!rnd(3))engine_change(0);pass(cpu);wrong+=differ()!=0;}
    }
    printf("{\"ui_closed\":true,\"opened\":%u,\"first_wrong\":%u,\"later_wrong\":%u,\"closing\":%u,\"changed\":%u,\"checked\":%u,\"old_way_wrote\":%u,\"skipped\":%u}\n",
        opened,first,wrong,closing,changed,kept,touched,skipped);return 0;
}
