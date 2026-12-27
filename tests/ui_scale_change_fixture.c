/* The construction tabs, the small event panel and the family of a citizen while the interface scale changes, with the
 * engine's command queue: SetPosition, SetScale and SetSize of one pass are executed by another thread during the next one,
 * here at random calls of our pass, with a second argument also in the same pass, because a full block of commands is handed
 * over at once (140E7FB20, 140E27810). Whatever the thread does, a pass at a scale has to end with the values of an
 * undisturbed process at that scale. The first argument starts the random numbers. Built together with
 * mobile_controls_fixture.c (its main is renamed), which provides the guest side. */
#include UI_SCALE_PRODUCTION
#include <assert.h>
extern unsigned scale;
extern uint64_t test_milliseconds;
void guest_destroy(uint64_t node,size_t size);
enum{TABS=9,PANELS=3,NODES=64,BYTES=0x600,COMMANDS=65536};
static const uint64_t box=UINT64_C(0x141D78A60),text=UINT64_C(0x141DED7D8),button=UINT64_C(0x141D79F78),view=UINT64_C(0x141D796F8);
typedef struct{uint64_t node,target;float v[4];}command;
static command queue[COMMANDS];static unsigned given,handed,before,done,same_pass,running,relayouts; /* handed: may be executed; before: of the passes before */
static uint64_t nodes[NODES],docked;static unsigned node_count,disturb,seed=1;
static CPU *cpu;
static unsigned pick(unsigned n){seed=seed*1664525u+1013904223u;return (seed>>16)%n;}
static unsigned known(uint64_t n){for(unsigned i=0;i<node_count;++i)if(nodes[i]==n)return 1;return 0;}
static void write_position(CPU *c){memcpy((void*)(uintptr_t)(c->rcx+0xc0),(void*)(uintptr_t)c->rdx,8);}
static void run(command *k){
    unsigned placing=phone_review_placing;phone_review_placing=0;running=1; /* the flag of the other thread */
    if(k->target==UINT64_C(0x140ec3fd0)){CPU c=*cpu;c.rcx=k->node;c.rdx=(uintptr_t)k->v;fp_mobile_ui_position(&c,write_position);}
    else if(k->target==UINT64_C(0x140ec39c0)){ /* 140F9836D, 140F9A4D0: 5 is the whole parent */
        wr32(k->node+0x138,(uint32_t)k->v[0]);
        if(k->v[0]==5){uint64_t parent=rd64(k->node+0x230);memcpy((void*)(uintptr_t)(k->node+0x100),(void*)(uintptr_t)(parent+0x100),8);wr64(k->node+0xc0,0);}
    }else memcpy((void*)(uintptr_t)(k->node+(k->target==UINT64_C(0x140ec46e0)?0xf0:0x100)),k->v,8);
    running=0;phone_review_placing=placing;
}
static void other_thread(unsigned commands){while(commands--&&done<handed)run(&queue[done++%COMMANDS]);}
static void order(uint64_t node,uint64_t target,const float *v){command *k=&queue[given++%COMMANDS];assert(given-done<COMMANDS);k->node=node;k->target=target;memcpy(k->v,v,16);}
int fixture_queue(CPU *c,uint64_t target){
    if(running||!known(c->rcx))return 0;
    relayouts+=target==UINT64_C(0x141096ae0);
    /* It would wait for a lock that our pass holds. */
    if(disturb&&!pick(3)&&!pthread_mutex_trylock(&input_mutex)){pthread_mutex_unlock(&input_mutex);other_thread(1+pick(6));}
    if(target==UINT64_C(0x140ec39c0)&&c->rcx==docked){order(docked,target,(const float[4]){(float)(uint32_t)c->rdx});return 1;}
    if(target!=UINT64_C(0x140ec3fd0)&&target!=UINT64_C(0x140ec46e0)&&target!=UINT64_C(0x140ec4c70)){
        if(target!=UINT64_C(0x140f99f00))return 0;
        CPU direct=*c;fp_mobile_ui_position(&direct,write_position);return 1;
    }
    const float *v=(const float*)(uintptr_t)c->rdx;
    if(target==UINT64_C(0x140ec4c70)){wrss(c->rcx+0x210,v[0]);wrss(c->rcx+0x214,v[1]);}
    if(same_pass&&disturb&&!pick(30))handed=given;
    order(c->rcx,target,v);return 1;
}
static uint64_t make(uint64_t type,const char *name,uint64_t parent,float x,float y,float s,float w,float h){
    static uint32_t id=910000;uint64_t n=(uintptr_t)calloc(1,BYTES);assert(node_count<NODES);nodes[node_count++]=n;
    wr64(n,GVA(type));wr32(n+0x1e4,++id);wr64(n+0x1d8,(uintptr_t)name);wr64(n+0x230,parent);wr32(n+0x270,9);wr32(n+0x1e0,type==button?0x10:0);
    if(parent){uint64_t *link=(uint64_t*)(uintptr_t)(parent+0x220);while(*link)link=(uint64_t*)(uintptr_t)(*link+0x240);*link=n;}
    wrss(n+0xc0,x);wrss(n+0xc4,y);wrss(n+0xf0,s);wrss(n+0xf4,s);wrss(n+0x12c,1);wrss(n+0x100,w);wrss(n+0x104,h);wrss(n+0x210,w);wrss(n+0x214,h);
    if(type==text){wrss(n+0x3a0,12);wrss(n+0x37c,w);wrss(n+0x380,0);wr8(n+0x384,1);wrss(n+0x4d0,48);wrss(n+0x4d4,13);wr64(n+0x3e8,1);}
    return n;
}
static uint64_t screen,panels_shown[PANELS],tab_row;
/* One frame: the interface pass at this scale, then the queue thread ends the commands of the pass before. */
static void pass(unsigned wanted){
    scale=wanted;test_milliseconds+=16;
    before=handed=given;if(!disturb)other_thread(~0u);
    CPU c=*cpu;c.rcx=screen;fp_mobile_ui_before(&c);c.rcx=screen;fp_mobile_ui_after(&c,screen);
    while(done<before)other_thread(1);
}
/* One pass after the panel opens for the first time the engine centres the row for the tabs that are shown. */
static void centre(void){order(tab_row,UINT64_C(0x140ec3fd0),(const float[4]){1,-5});}
static void shown(unsigned which,unsigned on){for(unsigned a=0x30;a<=0x1e0;a+=0x1b0)wr32(panels_shown[which]+a,(rd32(panels_shown[which]+a)&~2u)|(on?0:2u));}
typedef struct{float v[NODES][9];}picture;
static void look(picture *p){
    static const unsigned at[]={0xc0,0xc4,0xf0,0xf4,0x210,0x214,0x100,0x104,0x3a0};
    for(unsigned i=0;i<node_count;++i)for(unsigned j=0;j<9;++j)p->v[i][j]=rdss(nodes[i]+at[j]);
}
static unsigned differ(const picture *a,const picture *b,char *first,size_t size){
    unsigned count=0;
    for(unsigned i=0;i<node_count;++i)for(unsigned j=0;j<9;++j)if(!(fabsf(a->v[i][j]-b->v[i][j])<.02f)){
        if(!count++)snprintf(first,size,"%s field %u: %g, wanted %g",(const char*)(uintptr_t)rd64(nodes[i]+0x1d8),j,b->v[i][j],a->v[i][j]);
        break;
    }
    return count;
}
static void build(void){
    node_count=given=handed=before=done=0;
    screen=make(UINT64_C(0x141D7B0B0),"",0,0,0,1,1280,720);
    uint64_t panel=panels_shown[0]=make(box,"EXT_CONSTRUCTION_PANEL",screen,0,0,1,1280,300),header=make(box,"header",panel,150,100,1,980,60);
    uint64_t clip=make(box,"clip_element",header,0,0,1,980,30),row=tab_row=make(box,"BUILDING_TABS_PANEL",clip,-40.5f,-5,1,975,25);
    static const char *names[TABS]={"People","Medical","Food","Resources","Heating","Technology","Law","Purpose","Faith"};
    for(unsigned i=0;i<TABS;++i){
        uint64_t tab=make(button,names[i],row,52.5f+84*i,15.5f,.8f,105,30);wrss(tab+0xd0,-52.5f);wrss(tab+0xd4,-15);
        make(box,"TAB_BG",tab,4,27,1,100,25);make(text,"TEXT",tab,4,0,1,100,25);
    }
    uint64_t event=panels_shown[1]=make(box,"EXT_DILEMMA_SMALL_PANEL",screen,0,0,1,1280,720),mask=make(view,"SFX_MASK",event,149.6f,7,1,0,0);
    make(box,"SPLOTCH_BG",mask,446,-68,1,1600,1600);make(box,"foreground_image_anim",event,223,-34,1,800,800);
    uint64_t body=make(box,"MAIN",mask,0,0,1,1,1);make(text,"TITLE_TEXT",body,300,100,1,400,60);
    uint64_t citizen=panels_shown[2]=make(box,"CITIZEN_SUBPANEL",screen,900,100,1,331,500),state=make(box,"EXT_CITIZEN_STATE_DETAILS",citizen,0,0,1,331,400),family=make(box,"FAMILY_PANEL",state,0,200,1,331,80);
    uint64_t list=make(box,"CHILDREN_LIST",family,0,20,1,110,60);
    for(unsigned i=0;i<2;++i)make(text,"CITIZEN_NAME",make(box,"CITIZEN_ELEMENT",list,0,24*i,1,110,22),0,2,1,110,16);
    docked=make(text,"TEXT",make(box,"LONELY",family,30,0,1,270,20),0,0,1,270,20);wrss(docked+0x210,45);wrss(docked+0x214,1);wr32(docked+0x138,5);
}
static uint64_t named(const char *name){for(unsigned i=0;i<node_count;++i)if(!strcmp((const char*)(uintptr_t)rd64(nodes[i]+0x1d8),name))return nodes[i];abort();}
/* The engine takes a widget off the screen, deletes hundreds of others, the scale changes, and it puts the widget back, as it
 * does with the rows of a table (14109A4A0, 141099F90): its records have to be the old ones, with what we sent for it. A new
 * widget in the memory of a deleted one starts with none, even at a place that we sent for the old one. */
static unsigned away(const picture *wanted){
    static unsigned char memory[BYTES];
    build();for(unsigned n=0;n<8;++n)pass(200);
    uint64_t art=named("foreground_image_anim"),event=rd64(art+0x230),*link=(uint64_t*)(uintptr_t)(event+0x220);
    unsigned index=0;while(nodes[index]!=art)++index;
    unsigned enlarged=0;for(unsigned j=0;j<6;++j)enlarged+=fabsf(rdss(art+phone_review_offsets[j])-wanted->v[index][j])>1;
    assert(enlarged);
    while(*link!=art)link=(uint64_t*)(uintptr_t)(*link+0x240);
    *link=rd64(art+0x240);wr64(art+0x240,0);wr64(art+0x230,0);
    unsigned fresh=0;uint32_t id=990000;
    for(unsigned round=0;round<8;++round){
        for(unsigned i=0;i<600;++i){
            uint64_t n=(uintptr_t)memory;memset(memory,0,BYTES);wr64(n,GVA(box));wr32(n+0x1e4,++id);wr64(n+0x1d8,(uintptr_t)"");
            wrss(n+0xc0,i%2?70:10);wrss(n+0xf0,1);wrss(n+0xf4,1);wrss(n+0x100,30);wrss(n+0x104,30);wrss(n+0x210,30);wrss(n+0x214,30);
            ui_table_cpu=cpu;phone_review_saved *s=phone_review_save(n);
            fresh+=s&&s->before[0]==(i%2?70:10)&&!s->sents[0];
            phone_review_place(cpu,n,70,0);ui_table_cpu=NULL;guest_destroy(n,BYTES);
        }
        pass(200);
    }
    if(fresh!=8*600)return 1;
    for(unsigned n=0;n<4;++n)pass(100);
    link=(uint64_t*)(uintptr_t)(event+0x220);while(*link)link=(uint64_t*)(uintptr_t)(*link+0x240);*link=art;wr64(art+0x230,event);
    for(unsigned n=0;n<70;++n)pass(100); /* found by the complete walk of every 64th pass */
    for(unsigned j=0;j<8;++j){static const unsigned at[]={0xc0,0xc4,0xf0,0xf4,0x210,0x214,0x100,0x104};if(fabsf(rdss(art+at[j])-wanted->v[index][j])>.02f)return 2;}
    return 0;
}
/* The list of residents: the sizes and fonts at 100 after the list was used at 200, with the rows that the engine builds
 * from the columns (14109A640: +8c, below 0 the default of the table at +3f4). */
static uint64_t cells[2][2],rows[2],columns[2],row_list[2],text_list[2];
static void build_rows(uint64_t table){
    static float storage[2][64],cell[2][2][32];
    for(unsigned i=0;i<2;++i){
        rows[i]=(uintptr_t)storage[i];row_list[i]=rows[i];wr64(rows[i]+24,table);wr64(rows[i]+72,(uintptr_t)cells[i]);wr32(rows[i]+80,2);wrss(rows[i]+52,rdss(table+0x460));
        for(unsigned j=0;j<2;++j){
            cells[i][j]=(uintptr_t)cell[i][j];int font=(int)rd32(columns[j]+0x8c);if(font<0)font=(int)rd32(table+0x3f4);
            uint64_t t=make(text,"",0,j*120,0,1,115,20);wrss(t+0x3a0,font);wr64(cells[i][j]+8,t);wrss(cells[i][j]+52,font);
        }
    }
    wr64(table+0x2f0,(uintptr_t)row_list);wr32(table+0x2f8,2);
}
static unsigned residents(unsigned opened){
    node_count=0;scale=applied_scale=100;ui_table_cpu=cpu;
    uint64_t details=make(box,"EXT_RESIDENTS_DETAILS",0,0,0,1,331,260),table=make(UINT64_C(0x141DE15E0),"TABLE",details,0,16,1,311,303);
    uint64_t container=make(box,"",table,0,0,1,0,0);make(box,"background",container,0,0,1,311,33);
    uint64_t pane=make(UINT64_C(0x141DA74C8),"",container,0,33,1,64,60);
    static float column[2][64];for(unsigned j=0;j<2;++j)columns[j]=(uintptr_t)column[j];
    wr32(columns[0]+0x88,(uint32_t)-1);wr32(columns[0]+0x8c,(uint32_t)-1);wr32(columns[1]+0x88,12);wr32(columns[1]+0x8c,9);
    wr64(table+0x2a8,(uintptr_t)columns);wr32(table+0x2b0,2);wr32(table+0x3f0,11);wr32(table+0x3f4,10);wrss(table+0x460,20);wrss(table+0x464,500);
    if(opened){phone_table_rows(cpu,table);build_rows(table);phone_table_rows(cpu,table);}
    phone_tab_flow(cpu,details,"EXT_RESIDENTS_DETAILS");relayouts=0;
    wrss(table+0x104,290);phone_tab_flow(cpu,details,"EXT_RESIDENTS_DETAILS");wrss(table+0x104,303);
    if(relayouts)return 0; /* at 100 from the start the engine needs no help */
    for(unsigned again=0;again<2;++again){
        scale=applied_scale=200;++ui_pass;
        phone_table_rows(cpu,table);build_rows(table);phone_b_node(cpu,container,"");phone_b_node(cpu,pane,"");
        assert(rdss(container+0x210)==311&&rdss(container+0x214)==136&&rdss(pane+0x214)==97.5f&&rdss(rd64(cells[1][1]+8)+0x3a0)==13);
        wrss(table+0x104,136);phone_tab_flow(cpu,details,"EXT_RESIDENTS_DETAILS");
        scale=applied_scale=100;++ui_pass;
        /* The table gets its height back one pass later than the panel is laid out: then the buttons below it move. */
        phone_tab_flow(cpu,details,"EXT_RESIDENTS_DETAILS");wrss(table+0x104,303);relayouts=0;
        phone_tab_flow(cpu,details,"EXT_RESIDENTS_DETAILS");phone_tab_flow(cpu,details,"EXT_RESIDENTS_DETAILS");
        if(relayouts!=1)return 0;
        if(again)build_rows(table); /* closed during the change: the engine builds the rows before our pass sees the list */
        phone_table_rows(cpu,table);
        unsigned good=rdss(container+0x210)==0&&rdss(container+0x214)==0&&rdss(pane+0x210)==64&&rdss(pane+0x214)==60&&rdss(table+0x460)==20;
        for(unsigned i=0;i<2;++i)good&=rdss(rd64(cells[i][0]+8)+0x3a0)==10&&rdss(rd64(cells[i][1]+8)+0x3a0)==9&&rdss(rows[i]+52)==20;
        if(!good)return 0;
    }
    return 1;
}
/* The engine moves a text once whose font alone is ours, at any time of our pass: it has to stay there. */
static unsigned thrown_back(void){
    build();uint64_t choice=make(box,"CHOICE",named("MAIN"),0,0,1,300,60),caption=make(text,"TEXT",choice,10,0,1,200,20);
    unsigned count=0;shown(0,0);shown(2,0);disturb=1;for(unsigned n=0;n<4;++n)pass(200); /* fewer commands before its own */
    for(unsigned move=0;move<150;++move){
        float y=move%2?0:30;order(caption,UINT64_C(0x140ec3fd0),(const float[4]){10,y});
        for(unsigned n=0;n<4;++n)pass(200);
        disturb=0;pass(200);pass(200);disturb=1;count+=fabsf(rdss(caption+0xc4)-y)>.02f;
    }
    assert(rdss(caption+0x3a0)>12.01f);return count;
}
int main(int argc,char **argv){
    unsigned start=argc>1?(unsigned)atoi(argv[1]):1;same_pass=argc>2;
    static _Alignas(16) unsigned char stack[65536];
    unsigned char *image=calloc(1,0x4539000);assert(image);g_image_delta=(intptr_t)image-UINT64_C(0x140000000);
    CPU value={.rsp=(uintptr_t)stack+sizeof(stack)-32};cpu=&value;
    static const unsigned scales[3]={100,150,200};static picture wanted[3],seen;
    wrss(GVA(0x142980E60),1280);wrss(GVA(0x142980E64),720);
    atomic_store(&saved_controller,(uintptr_t)calloc(1,0x1000)); /* the HUD scale applies only in a city */
    unsigned list=residents(0)&&residents(1);
    build();centre();for(unsigned i=0;i<3;++i){for(unsigned n=0;n<8;++n)pass(scales[i]);look(&wanted[i]);}
    char first[160]="";unsigned enlarged=differ(&wanted[0],&wanted[2],first,sizeof(first));assert(enlarged>20);
    char messages[3][160]={""};disturb=0;unsigned lost=away(&wanted[0]);seed=start;unsigned thrown=thrown_back();seed=start;disturb=1;unsigned wrong[3]={0},looks[3]={0},changes=0;disturb=1;
    for(unsigned round=0;round<30;++round){
        build();unsigned now=2;
        for(unsigned change=0;change<12;++change,++changes){
            for(unsigned n=0;n<PANELS;++n)shown(n,pick(3)!=0);
            for(unsigned n=0,passes=1+3*!change+pick(12);n<passes;++n){pass(scales[now]);if(!change&&n==1)centre();}
            /* Closed or open, the panels are at rest and then shown. */
            unsigned next=pick(3);for(unsigned n=0,passes=1+pick(4);n<passes;++n)pass(scales[next]);
            for(unsigned n=0;n<PANELS;++n)shown(n,1);
            for(unsigned n=0;n<3;++n)pass(scales[next]);
            /* A widget placed within a parent whose own commands run in the same pass may be off for a frame, not longer. */
            if(same_pass){disturb=0;pass(scales[next]);pass(scales[next]);disturb=1;}
            now=next;look(&seen);++looks[now];
            char message[160];if(differ(&wanted[now],&seen,message,sizeof(message))&&!wrong[now]++)memcpy(messages[now],message,160);
        }
    }
    printf("{\"residents\":%u,\"lost\":%u,\"thrown\":%u,\"changes\":%u,\"enlarged\":%u,\"looks\":[%u,%u,%u],\"wrong\":[%u,%u,%u],\"first\":[\"%s\",\"%s\",\"%s\"]}\n",
        list,lost,thrown,changes,enlarged,looks[0],looks[1],looks[2],wrong[0],wrong[1],wrong[2],messages[0],messages[1],messages[2]);
    return 0;
}
