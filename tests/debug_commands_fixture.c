#define _GNU_SOURCE
#include "debug_commands.h"
#include "port_settings.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int64_t g_image_delta;
static uint64_t now=1000;
static unsigned enabled=1,dispatches,original_calls,event_calls,message_calls,dilemma_calls;
static char command_property[96],list_property[96];
static unsigned char cheat_system[0x80],message[0x40];
static unsigned char localization[0x100];
static uint16_t title_ru[]={0x41c,0x435,0x43d,0x44e,0x20,0xd83d,0xde00,0};
static uint64_t resolved;
#ifdef _WIN32
int fixture_clock_gettime(clockid_t clock,struct timespec *t){(void)clock;t->tv_sec=now/1000;t->tv_nsec=(now%1000)*1000000;return 0;}
#else
int clock_gettime(clockid_t clock,struct timespec *t){(void)clock;t->tv_sec=now/1000;t->tv_nsec=(now%1000)*1000000;return 0;}
#endif
int __system_property_get(const char *key,char *out){
    const char *value=!strcmp(key,"debug.fp.devcmd")?command_property:!strcmp(key,"debug.fp.devcmd_list")?list_property:"";
    strcpy(out,value);return (int)strlen(value);
}
uint32_t fp_port_setting_get(uint32_t key){assert(key==FP_SETTING_DEBUG_MENU);return enabled;}
void fp_mobile_debug_menu_request(void){++original_calls;}
void win64_region_add(uint64_t p,size_t n,int write){(void)p;(void)n;(void)write;}
void win64_region_remove(uint64_t p){(void)p;}
void dispatch(CPU *cpu,uint64_t target){
    ++dispatches;
    if(target==UINT64_C(0x140E84CD0)){
        resolved=!strcmp((const char*)(uintptr_t)cpu->rdx,"UI/Android/Debug/Title")?(uintptr_t)title_ru:0;
        cpu->rax=(uintptr_t)&resolved;cpu->rsp+=8;return;
    }
    if(target==UINT64_C(0x1411BA770))wr32((uintptr_t)cheat_system+0x68,rd32((uintptr_t)cheat_system+0x68)|(unsigned)cpu->rdx);
    else if(target==UINT64_C(0x1411BA660))wr32((uintptr_t)cheat_system+0x68,rd32((uintptr_t)cheat_system+0x68)&~(unsigned)cpu->rdx);
    else if(target==UINT64_C(0x14123CD10)){assert(!strcmp((const char*)(uintptr_t)cpu->rcx,"dilemma_test"));++dilemma_calls;}
    else if(target==UINT64_C(0x14123E5E0)){assert(!strcmp((const char*)(uintptr_t)cpu->rcx,"event_test")&&!cpu->rdx);++event_calls;}
    else if(target==UINT64_C(0x141A27920)){assert(rd64(cpu->rdx+0x18)==(uintptr_t)message);++message_calls;}
    else if(target==UINT64_C(0x141A1D740)){}
    else if(target==UINT64_C(0x141A1D5F0)){assert(rd64(cpu->rdx+0x18)<=1);}
    else assert(!"unexpected guest dispatch");
    cpu->rax=0;cpu->rsp+=8;
}
static void group(uint64_t table,unsigned char *category,uint64_t *items,unsigned n,uint64_t *groups){
    wr64((uintptr_t)category,(uintptr_t)"category");wr64((uintptr_t)category+0x18,(uintptr_t)items);wr32((uintptr_t)category+0x20,n);
    groups[0]=(uintptr_t)category;wr64(GVA(table),(uintptr_t)groups);wr32(GVA(table+8),1);
}
static char *snapshot(uint64_t *epoch){
    size_t n=frostpunk_debug_snapshot(NULL,0);assert(n);char *s=malloc(n);assert(s&&frostpunk_debug_snapshot(s,n)==n);
    *epoch=strtoull(s,NULL,10);return s;
}
static void identifier(const char *s,const char *prefix,char out[64]){
    char pattern[80];snprintf(pattern,sizeof(pattern),"C\t%s.",prefix);const char *at=strstr(s,pattern);assert(at);at+=2;
    size_t n=strcspn(at,"\t");assert(n<64);memcpy(out,at,n);out[n]=0;
}
int main(void){
    void *image=calloc(1,0x5000000);assert(image);g_image_delta=(intptr_t)image-INT64_C(0x140000000);
    _Alignas(16) unsigned char stack[65536]={0},dilemma[0x180]={0},event[0x180]={0};
    unsigned char cats[3][0x30]={{0}};uint64_t items[3][2]={{0}},groups[3][1]={{0}};
    wr64((uintptr_t)dilemma,(uintptr_t)"dilemma_test");wr64((uintptr_t)event,(uintptr_t)"event_test");
    wr64((uintptr_t)message,(uintptr_t)"shared message vtable bytes");
    wr64((uintptr_t)message+0x18,(uintptr_t)"message_test");wr64((uintptr_t)message+0x20,1);wr64((uintptr_t)message+0x28,2);
    items[0][0]=items[0][1]=(uintptr_t)dilemma;items[1][0]=(uintptr_t)event;items[2][0]=(uintptr_t)message;
    group(UINT64_C(0x143FC4870),cats[0],items[0],2,groups[0]);
    group(UINT64_C(0x143FC8C68),cats[1],items[1],1,groups[1]);
    group(UINT64_C(0x143FCA428),cats[2],items[2],1,groups[2]);
    wr64(GVA(0x143FBD7A8),(uintptr_t)cheat_system);
    CPU cpu={.rsp=(uintptr_t)stack+sizeof(stack)-32,.rcx=123};CPU saved=cpu;
    fp_debug_tick(&cpu,42,1);assert(frostpunk_debug_state()==1);now+=199;fp_debug_tick(&cpu,42,1);assert(frostpunk_debug_state()==1);
    ++now;fp_debug_tick(&cpu,42,1);assert(frostpunk_debug_state()==3&&!memcmp(&saved,&cpu,sizeof(cpu)));
    uint64_t epoch;char *s=snapshot(&epoch);unsigned count=0;for(char *p=s;(p=strstr(p,"\nC\t"));++p)++count;
    assert(count==33&&strstr(s,"\nX\t0\n"));char did[64],eid[64],mid[64];identifier(s,"dilemma",did);identifier(s,"event",eid);identifier(s,"message",mid);free(s);
    assert(!strcmp(mid,"message.00000000000000010000000000000002"));
    assert(!frostpunk_debug_submit("flag.00000002",epoch+1));
    assert(frostpunk_debug_submit("flag.00000002",epoch));assert(!dispatches);
    fp_debug_tick(&cpu,42,1);assert(rd32((uintptr_t)cheat_system+0x68)==2&&dispatches==1);
    assert(frostpunk_debug_submit("flag.00000002",epoch));fp_debug_tick(&cpu,42,1);assert(!rd32((uintptr_t)cheat_system+0x68));
    assert(frostpunk_debug_submit(did,epoch)&&frostpunk_debug_submit(eid,epoch)&&frostpunk_debug_submit(mid,epoch));
    for(unsigned i=0;i<3;++i)fp_debug_tick(&cpu,42,1);assert(dilemma_calls==1&&event_calls==1&&message_calls==1);
    for(unsigned i=0;i<16;++i)assert(frostpunk_debug_submit("original",epoch));assert(!frostpunk_debug_submit("original",epoch));
    fp_debug_tick(&cpu,42,1);assert(original_calls==1);enabled=0;fp_debug_tick(&cpu,42,1);assert(!frostpunk_debug_submit("original",epoch));
    enabled=1;now+=300;fp_debug_tick(&cpu,42,1);now+=200;fp_debug_tick(&cpu,42,1);assert(original_calls==1);
    strcpy(command_property,eid);strcpy(list_property,"1");now+=300;fp_debug_tick(&cpu,42,1);assert(event_calls==2);
    now+=300;fp_debug_tick(&cpu,42,1);assert(event_calls==2);
    command_property[0]=0;now+=300;fp_debug_tick(&cpu,42,1);strcpy(command_property,eid);now+=300;fp_debug_tick(&cpu,42,1);assert(event_calls==3);
    frostpunk_debug_modal(1);fp_debug_tick(&cpu,42,1);assert((frostpunk_debug_state()&4)!=0);
    wr64(GVA(0x142983988),(uintptr_t)localization);wr64((uintptr_t)localization+0x90,1);
    fp_debug_tick(&cpu,42,1);s=snapshot(&epoch);assert(strstr(s,"T\tTitle\t\xd0\x9c\xd0\xb5\xd0\xbd\xd1\x8e \xf0\x9f\x98\x80\n"));free(s);
    fp_debug_reset();assert(!frostpunk_debug_state()&&!frostpunk_debug_snapshot(NULL,0)&&!frostpunk_debug_submit(eid,epoch));
    fp_debug_tick(&cpu,43,1);now+=200;fp_debug_tick(&cpu,43,1);s=snapshot(&epoch);char next[64];identifier(s,"event",next);assert(!strcmp(next,eid));free(s);
    /* V2 regression: 583 polymorphic messages sharing one vtable, including
     * duplicate names/GUIDs, missing names/GUIDs and a repeated category alias. */
    unsigned char (*many)[0xb8]=calloc(582,sizeof(*many));char (*names)[40]=calloc(582,sizeof(*names));
    uint64_t *many_items=calloc(584,sizeof(*many_items));assert(many&&names&&many_items);
    many_items[0]=(uintptr_t)message;many_items[583]=(uintptr_t)message;
    for(unsigned i=0;i<582;++i){snprintf(names[i],40,"message_test_%03u",i);
        wr64((uintptr_t)many[i],rd64((uintptr_t)message));wr64((uintptr_t)many[i]+0x18,(uintptr_t)names[i]);
        wr64((uintptr_t)many[i]+0x20,i+10);wr64((uintptr_t)many[i]+0x28,3);many_items[i+1]=(uintptr_t)many[i];}
    strcpy(names[1],names[0]);wr64((uintptr_t)many[1]+0x20,rd64((uintptr_t)many[0]+0x20));
    for(unsigned i=2;i<4;++i){wr64((uintptr_t)many[i]+0x18,0);wr64((uintptr_t)many[i]+0x20,0);wr64((uintptr_t)many[i]+0x28,0);}
    group(UINT64_C(0x143FCA428),cats[2],many_items,584,groups[2]);
    assert(frostpunk_debug_submit("refresh",epoch));fp_debug_tick(&cpu,43,1);fp_debug_tick(&cpu,43,1);s=snapshot(&epoch);
    count=0;char ids[615][64];unsigned message_count=0;
    for(char *p=s;(p=strstr(p,"\nC\t"));){p+=3;assert(count<615);size_t n=strcspn(p,"\t");assert(n<64);
        memcpy(ids[count],p,n);ids[count][n]=0;for(unsigned i=0;i<count;++i)assert(strcmp(ids[i],ids[count]));
        if(!strncmp(ids[count],"message.",8))++message_count;++count;}
    assert(count==615&&message_count==583&&strstr(s,"\nX\t0\n")&&strstr(s,"Messages: message_test_581"));
    assert(!strstr(s,"shared message vtable bytes"));free(s);
    fp_debug_reset();fp_debug_tick(&cpu,44,1);now+=200;fp_debug_tick(&cpu,44,1);s=snapshot(&epoch);
    char stable[64];identifier(s,"message",stable);assert(!strcmp(stable,mid));free(s);
    assert(!memcmp(&saved,&cpu,sizeof(cpu)));fp_debug_reset();free(many_items);free(names);free(many);free(image);
    puts("debug commands fixture: PASS (33 base / 615 stress entries, 583 unique messages, queue, epochs, properties, UTF-8, CPU preserved)");return 0;
}
