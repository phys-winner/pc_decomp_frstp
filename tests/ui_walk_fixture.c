/* The short restore walk against the complete one, on random widget trees that change between the passes.
 * Built together with mobile_controls_fixture.c (its main is renamed), which provides the guest side. */
#include "../android/host/mobile_controls.c"
#include <assert.h>

enum { NODES = 6000, SCREENS = 2, PASSES = 6000 };
static unsigned char (*pool)[0x600];
static uint64_t random_state = 0x9E3779B97F4A7C15u;
static unsigned rnd(unsigned n){random_state^=random_state<<13;random_state^=random_state>>7;random_state^=random_state<<17;return (unsigned)((random_state>>33)%n);}
static uint64_t at(unsigned i){return (uintptr_t)pool[i];}
static uint32_t next_id=1000;
static void fresh(unsigned i){
    uint64_t n=at(i);memset(pool[i],0,0x600);
    static const uint64_t types[]={UINT64_C(0x141D78A60),UINT64_C(0x141DED7D8),UINT64_C(0x141DE0A48),UINT64_C(0x141D796F8)};
    wr64(n,GVA(i<SCREENS?UINT64_C(0x141D7B0B0):types[rnd(4)]));wr32(n+0x1e4,++next_id);
    wrss(n+0xf0,1);wrss(n+0xf4,1);wrss(n+0x100,100);wrss(n+0x104,20);wrss(n+0x210,100);wrss(n+0x214,20);
    wrss(n+0xc0,(float)rnd(600));wrss(n+0xc4,(float)rnd(300));
    if(rd64(n)==GVA(0x141DED7D8)){wrss(n+0x3a0,14);wrss(n+0x37c,100);wrss(n+0x4d0,80);wrss(n+0x4d4,18);}
}
static void detach(uint64_t n){
    uint64_t parent=rd64(n+0x230);if(!parent)return;
    uint64_t *link=(uint64_t*)(uintptr_t)(parent+0x220);
    while(*link!=n)link=(uint64_t*)(uintptr_t)(*link+0x240);
    *link=rd64(n+0x240);wr64(n+0x230,0);wr64(n+0x240,0);
}
static unsigned inside(uint64_t n,uint64_t maybe_child){for(;maybe_child;maybe_child=rd64(maybe_child+0x230))if(maybe_child==n)return 1;return 0;}
static unsigned children(uint64_t n){unsigned c=0;for(uint64_t k=rd64(n+0x220);k;k=rd64(k+0x240))++c;return c;}
static void attach(uint64_t n,uint64_t parent){
    unsigned level=0;for(uint64_t p=parent;p;p=rd64(p+0x230))++level;
    if(inside(n,parent)||level>12||children(parent)>200)return;
    detach(n);wr64(n+0x230,parent);wr64(n+0x240,rd64(parent+0x220));wr64(parent+0x220,n);
}
static uint64_t root_of(uint64_t n){while(rd64(n+0x230))n=rd64(n+0x230);return n;}
static int ui_walk_test(const CPU *caller){
    CPU cpu=*caller;pool=calloc(NODES,0x600);assert(pool);
    for(unsigned i=0;i<NODES;++i)fresh(i);
    for(unsigned i=SCREENS;i<NODES;++i)if(rnd(20))attach(at(i),at(rnd(i<40?SCREENS:i)));
    unsigned long long visits_all=0,visits_few=0,restored=0,late=0,moved=0;unsigned waiting=0,longest=0;
    unsigned walks=phone_review_full_walks;
    for(unsigned pass=0;pass<PASSES;++pass){
        static unsigned shown;if(!rnd(pass<PASSES/2?8:400))shown=!shown;
        uint64_t screen=at(shown);++ui_pass;
        /* What the complete walk would give back, in its order. */
        unsigned all=50000,few=50000,a=0,b=0;uint64_t x=0,y=0;
        phone_review_list(screen,0,&all,0,&x,&a);phone_review_list(screen,0,&few,1,&y,&b);
        static uint64_t expected[NODES];unsigned count=0;
        for(unsigned i=0;i<phone_review_table.count;++i){
            uint64_t n=phone_review_nodes[i].node;
            if(!phone_review_nodes[i].active||rd32(n+0x1e4)!=phone_review_nodes[i].id||root_of(n)!=screen||rd8(n+0x40e))continue;
            unsigned blocked=0;for(uint64_t p=rd64(n+0x230);p;p=rd64(p+0x230)){
                int k=phone_review_find(p);
                if(k>=0&&phone_review_nodes[k].active&&rd8(p+0x40e))blocked=1; /* a pending owner hides its children from both walks */
            }
            if(!blocked)expected[count++]=n;
        }
        unsigned known=phone_review_left;
        phone_review_release(&cpu,screen);
        visits_all+=50000-all;visits_few+=50000-few;
        unsigned remained=0;
        for(unsigned i=0;i<count;++i){
            int k=phone_review_find(expected[i]);
            if(k>=0&&phone_review_nodes[k].active)++remained;
        }
        restored+=count-remained;
        /* Only a widget that an earlier complete walk could not reach may wait, and only for the complete walk of the next pass. */
        if(remained){assert(known);late+=remained;if(++waiting>longest)longest=waiting;assert(waiting<=2);}else waiting=0;
        if(!known&&!phone_review_path_full&&x==y)assert(a==b);
        unsigned owned=0;for(unsigned i=0;i<phone_review_table.count;++i)owned+=phone_review_nodes[i].active!=0;
        assert(owned==phone_review_owned);
        /* The interface takes widgets of this screen again, most of them the same as before. */
        for(unsigned i=0;i<40;++i){
            uint64_t n=at(rnd(10)?SCREENS+i*7:SCREENS+rnd(NODES-SCREENS));
            if(root_of(n)!=screen||rd8(n+0x40e))continue;
            phone_review_saved *s=phone_review_save(n);
            if(s){wrss(n+0xc0,rdss(n+0xc0)+1);s->after[0]=rdss(n+0xc0);for(unsigned j=1;j<phone_review_fields(n);++j)s->after[j]=rdss(n+phone_review_offsets[j]);}
        }
        /* The game changes the tree. */
        if(!rnd(3)){
            unsigned i=SCREENS+rnd(NODES-SCREENS);uint64_t n=at(i);
            switch(rnd(7)){
            case 0: detach(n);break;
            case 1: attach(n,at(rnd(NODES)));++moved;break;
            case 2: wr8(n+0x40e,!rd8(n+0x40e));break;
            case 3: for(uint64_t c;(c=rd64(n+0x220));)detach(c);detach(n);fresh(i);attach(n,at(rnd(NODES)));break;   /* freed, address used again */
            case 4: wr32(n+0x1e4,++next_id);break;
            case 5: wr64(n,GVA(rd64(n)==GVA(0x141DE0A48)?UINT64_C(0x141D796F8):UINT64_C(0x141DE0A48)));break;
            default: attach(n,at(rnd(SCREENS)));
            }
        }
    }
    assert(restored>1000&&visits_few*20<visits_all&&phone_review_full_walks-walks<PASSES/7);
    printf("{\"ui_walk\":true,\"passes\":%u,\"restored\":%llu,\"late\":%llu,\"longest_wait\":%u,\"moved\":%llu,\"complete_walks\":%u,\"visits\":[%llu,%llu]}\n",
        (unsigned)PASSES,restored,late,longest,moved,phone_review_full_walks-walks,visits_all,visits_few);
    free(pool);return 0;
}
int main(void){
    static _Alignas(16) unsigned char stack[65536];
    unsigned char *image=calloc(1,0x4539000);assert(image);g_image_delta=(intptr_t)image-UINT64_C(0x140000000);
    CPU cpu={.rsp=(uintptr_t)stack+sizeof(stack)-32};
    return ui_walk_test(&cpu);
}
