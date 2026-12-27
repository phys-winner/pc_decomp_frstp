/* A technology name through whole UI passes (ui_rows_walk, technology_contents, phone_fix_snapshot_text, phone_fix_reassert)
 * with random changes by the engine. Prints the drawn state of every pass; the test compares two builds line by line.
 * Built together with mobile_controls_fixture.c (its main is renamed), which provides the guest side.
 * Engine model: SetSize writes +0x210 and queues size and pivot; glyph layout breaks the words greedily. */
#include TECH_NAME_PRODUCTION
#include <assert.h>
extern void fixture_set_scale(unsigned);
static unsigned layouts,sizes;
static float words[8];static unsigned word_count;
static struct{uint64_t node;float w,h;}queue[512];static unsigned queued;
static void (*between)(void);
void fixture_name_size(uint64_t n,const float *v){wrss(n+0x210,v[0]);wrss(n+0x214,v[1]);++sizes;assert(queued<512);queue[queued].node=n;queue[queued].w=v[0];queue[queued++].h=v[1];}
void fixture_name_scale(void){if(between){void (*run)(void)=between;between=NULL;run();}}
void fixture_name_layout(uint64_t n){
    ++layouts;float f=rdss(n+0x3a0),wrap=rdss(n+0x37c),line=0,ink=0;unsigned lines=1;if(!(wrap>0)||!rd8(n+0x384))wrap=1e9f;
    for(unsigned i=0;i<word_count;++i){float w=words[i]*f,next=line>0?line+.3f*f+w:w;if(line>0&&next>wrap){++lines;next=w;}line=next;ink=fmaxf(ink,line);}
    wrss(n+0x4d0,ink);wrss(n+0x4d4,lines*f);
}
static void drain(void){for(unsigned i=0;i<queued;++i){uint64_t n=queue[i].node;wrss(n+0x100,queue[i].w);wrss(n+0x104,queue[i].h);
    uint64_t l=rd64(n+0x1e8);if(l&&!rd32(l+0x134)){wrss(n+0xd0,-.5f*queue[i].w);wrss(n+0xd4,-.5f*queue[i].h);}}queued=0;}
static uint64_t make(uint64_t type,const char *name,uint64_t parent,float w,float h){
    static uint32_t id=112200;uint64_t n=(uintptr_t)calloc(1,0x600);assert(n&&id<112300);
    wr64(n,GVA(type));wr32(n+0x1e4,id++);wr64(n+0x1d8,(uintptr_t)name);wr64(n+0x230,parent);
    if(parent){uint64_t last=rd64(parent+0x220);if(!last)wr64(parent+0x220,n);else{while(rd64(last+0x240))last=rd64(last+0x240);wr64(last+0x240,n);}}
    wrss(n+0xf0,1);wrss(n+0xf4,1);wrss(n+0x12c,1);wrss(n+0x100,w);wrss(n+0x104,h);wrss(n+0x210,w);wrss(n+0x214,h);return n;
}
static unsigned seed=1;static unsigned pick(unsigned n){seed=seed*1664525u+1013904223u;return (seed>>16)%n;}
static uint64_t root,panel,entry,plate[3],name;static CPU *cpu;static const float W=100,H=23;
static void new_words(void){word_count=1+pick(4);for(unsigned i=0;i<word_count;++i)words[i]=1.5f+.25f*pick(19);wr64(name+0x3e8,rd64(name+0x3e8)+64);}
static void pass(unsigned scale,unsigned late){
    fixture_set_scale(scale);applied_scale=scale;++ui_pass;++phone_fix_pass;unsigned budget=50000;
    float width=1280.f*100/scale,height=576.f*100/scale;wrss(GVA(0x142980E60),width);wrss(GVA(0x142980E64),height);
    ui_rows_walk(cpu,root,0,ui_rows_enabled(),0,&budget);if(!late)drain();
    budget=50000;technology_contents(cpu,panel,0,&budget,width,height);if(!late)drain();
    phone_fix_snapshot_text(cpu);phone_fix_reassert(cpu);drain();
}
static void show(const char *tag,unsigned step){
    printf("%s %u font=%.3f wrap=%.3f limit=%u ink=%.3f lines=%.3f req=%.3f,%.3f left=%.3f top=%.3f scale=%.5f plate=%.2f\n",tag,step,rdss(name+0x3a0),rdss(name+0x37c),
        rd8(name+0x384),rdss(name+0x4d0),rdss(name+0x4d4),rdss(name+0x210),rdss(name+0x214),rdss(name+0xc0)+rdss(name+0xd0)*rdss(name+0xf0),
        rdss(name+0xc4)+rdss(name+0xd4)*rdss(name+0xf4),rdss(name+0xf0),rdss(plate[1]+0x210+4));
}
/* phone_review_box while the queue still holds the authored size that phone_review_restore asked for. */
static uint64_t box;static float authored[2]={200,60};
static void authored_size(void){wrss(box+0x100,authored[0]);wrss(box+0x104,authored[1]);wrss(box+0xd0,-.5f*authored[0]);wrss(box+0xd4,-.5f*authored[1]);}
static unsigned review_box(void){
    unsigned wrong=0;applied_scale=200;
    for(unsigned kind=0;kind<3;++kind){ /* pivot follows the size; own pivot in layout mode 1; own pivot in mode 0 */
        box=make(UINT64_C(0x141D78A60),"BOX",root,authored[0],authored[1]);uint64_t l=(uintptr_t)calloc(1,0x200);wr32(l+0x134,kind==1);wr64(box+0x1e8,l);
        if(kind)wrss(box+0xd0,-7),wrss(box+0xd4,-9);else authored_size();
        assert(phone_review_save(box));between=kind?NULL:authored_size;
        phone_review_box(cpu,box,40,30,320,90,.5f,.5f);assert(!between);
        float px=kind?rdss(box+0xd0):-160,py=kind?rdss(box+0xd4):-45;
        if(fabsf(rdss(box+0xc0)+px*.5f-40)>.01f||fabsf(rdss(box+0xc4)+py*.5f-30)>.01f)++wrong;
        queued=0;
    }
    return wrong;
}
int main(void){
    static _Alignas(16) unsigned char stack[65536];unsigned char *image=calloc(1,0x4539000);assert(image);g_image_delta=(intptr_t)image-UINT64_C(0x140000000);
    CPU value={.rsp=(uintptr_t)stack+sizeof(stack)-32};cpu=&value;const uint64_t c=UINT64_C(0x141D78A60);
    root=make(UINT64_C(0x141D7B0B0),"",0,1280,720);panel=make(c,"EXT_TECHNOLOGY_PANEL",root,1280,720);wr32(panel+0x270,1);
    uint64_t tree=make(c,"TECHTREE",make(c,"TECHTREE_PARENT",make(c,"ANI",panel,1280,720),1280,720),1280,720);
    entry=make(c,"TECH_ENTRY",tree,96,96);uint64_t d=make(c,"DESCRIPTION",entry,102,23);wrss(d+0xc0,-3);wrss(d+0xc4,70);
    const char *parts[]={"blur","bg","stroke"};for(unsigned i=0;i<3;++i)plate[i]=make(c,parts[i],d,102,23);
    name=make(UINT64_C(0x141DED7D8),"TECH_NAME",d,W,H);uint64_t l=(uintptr_t)calloc(1,0x200);wr64(name+0x1e8,l);
    wrss(name+0xd0,-W/2);wrss(name+0xd4,-H/2);wrss(name+0xc0,51);wrss(name+0xc4,11);
    wrss(name+0x3a0,12);wrss(name+0x37c,W);wr8(name+0x384,1);wr64(name+0x3e8,4096);new_words();fixture_name_layout(name);
    static const unsigned scales[]={200,200,150,125,100};unsigned scale=200,settled=0,settled_layouts=0,settled_sizes=0;
    for(unsigned step=0;step<1500;++step){
        switch(pick(5)){
        case 0:scale=scales[pick(5)];break;
        case 1:new_words();fixture_name_layout(name);break;                              /* another text */
        case 2:wrss(entry+0xf0,1+.1f*pick(4));wrss(entry+0xf4,rdss(entry+0xf0));break;   /* the chosen entry grows */
        case 3:wrss(name+0x3a0,12);wrss(name+0x37c,W);wrss(name+0x380,0);fixture_name_layout(name);break; /* the engine applies its template to the text */
        default:break;}
        unsigned passes=12+pick(4),late=pick(2),again=pick(4)?0:2+pick(3); /* the engine asks for its size in some passes in a row */
        for(unsigned i=0;i<passes+again;++i){
            if(i<again){float size[4]={W,H,0,0};fixture_name_size(name,size);}
            layouts=sizes=0;pass(scale,late);show("pass",step);
            if(i+1==passes+again&&scale>100){++settled;settled_layouts+=layouts;settled_sizes+=sizes;}
        }
    }
    unsigned boxes=review_box();
    printf("{\"tech_name_layout\":true,\"settled\":%u,\"layouts\":%u,\"sizes\":%u,\"review_box_wrong\":%u}\n",settled,settled_layouts,settled_sizes,boxes);
    return 0;
}
