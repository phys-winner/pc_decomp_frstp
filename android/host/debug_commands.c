#define _GNU_SOURCE
#include "debug_commands.h"
#include "port_settings.h"
#include "mobile_controls.h"
#include "win64.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#define EXPORT __attribute__((visibility("default")))
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
enum { FLAG, ACTION, DILEMMA, EVENT, MESSAGE, ORIGINAL };
enum { QUEUE_SIZE=16, MAX_ENTRIES=65536, TEXT_SIZE=512 };
typedef struct {const char *key,*fallback;} debug_word;
typedef struct {unsigned mask,kind,safe;const char *key;} debug_flag;
#include "debug_commands_data.inc"
typedef struct {char id[64],name[256],raw[256];unsigned kind,value,safe,state;uint64_t definition;} debug_entry;
typedef struct {char id[64];uint64_t epoch;} debug_request;
static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
static _Atomic unsigned public_state,modal;
static _Atomic uint64_t epoch=1;
static debug_request queue[QUEUE_SIZE];
static unsigned queue_count;
/* Guest objects belong exclusively to fp_debug_tick's game thread. Java sees only wire copies. */
static debug_entry *catalog;
static size_t catalog_count,catalog_capacity;
static char words[COUNT(debug_words)][TEXT_SIZE];
static char *wire;
static size_t wire_size;
static uint64_t owner,ready_since,language_stamp[4];
static unsigned dirty=1,overflow,previous_mask;

static uint64_t milliseconds(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
static uint64_t invoke(CPU *cpu,uint64_t target,uint64_t a,uint64_t b,uint64_t c,uint64_t d){
    CPU call=*cpu;call.rsp=(call.rsp-12288)&~UINT64_C(15);
    call.rcx=a;call.rdx=b;call.r8=c;call.r9=d;
    push64(&call,UINT64_C(0xe5ee0010));dispatch(&call,target);return call.rax;
}
static void clean(char *out,size_t size,const char *in){
    size_t n=0;if(in)while(in[n]&&n+1<size){unsigned char c=(unsigned char)in[n];out[n]=(c<32||c==127)?' ':in[n];++n;}
    /* Do not leave a truncated UTF-8 sequence at the end. */
    if(in&&in[n])while(n&&((unsigned char)out[n-1]&0xc0)==0x80)--n;
    if(in&&in[n]&&n&&(unsigned char)out[n-1]>=0xc0)--n;
    out[n]=0;
}
static void wide_utf8(char *out,size_t size,uint64_t text){
    size_t n=0;
    for(unsigned i=0;text&&i<8192;++i){unsigned cp=rd16(text+2*i);if(!cp)break;
        if(cp>=0xd800&&cp<=0xdbff){unsigned next=rd16(text+2*(i+1));if(next<0xdc00||next>0xdfff)cp=0xfffd;else{cp=0x10000+((cp-0xd800)<<10)+next-0xdc00;++i;}}
        else if(cp>=0xdc00&&cp<=0xdfff)cp=0xfffd;
        if(cp<32||cp==127)cp=' ';
        unsigned count=cp<128?1:cp<2048?2:cp<65536?3:4;if(n+count>=size)break;
        if(count==1)out[n++]=(char)cp;
        else{for(unsigned j=count-1;j;j--)out[n+j]=(char)(0x80|((cp>>(6*(count-1-j)))&63));
            out[n]=(char)((count==2?0xc0:count==3?0xe0:0xf0)|(cp>>(6*(count-1))));n+=count;}
    }
    out[n]=0;
}
static void translate(CPU *cpu,const char *key,const char *fallback,char *out,size_t size){
    uint64_t localization=rd64(GVA(0x142983988));clean(out,size,fallback);if(!localization)return;
    char full[128];snprintf(full,sizeof(full),"UI/Android/Debug/%s",key);
    CPU c=*cpu;c.rsp=(c.rsp-12288)&~UINT64_C(15);c.rcx=localization;c.rdx=(uintptr_t)full;c.r8=GVA(0x142980530);c.r9=0;
    wr64(c.rsp+0x20,1);wr64(c.rsp+0x28,0);
    win64_region_add((uintptr_t)full,sizeof(full),0);
    push64(&c,UINT64_C(0xe5ee0010));dispatch(&c,UINT64_C(0x140E84CD0));
    win64_region_remove((uintptr_t)full);
    if(c.rax&&rd64(c.rax)){
        char value[TEXT_SIZE];wide_utf8(value,sizeof(value),rd64(c.rax));
        if(*value&&strcmp(value,full)&&strcmp(value+(*value=='@'),full))clean(out,size,value);
    }
}
static const char *word(const char *key){for(size_t i=0;i<COUNT(debug_words);++i)if(!strcmp(key,debug_words[i].key))return words[i];return key;}
static debug_entry *add(const char *id,const char *name,const char *raw,unsigned kind,unsigned value,unsigned safe,uint64_t definition){
    for(size_t i=0;i<catalog_count;++i)if(!strcmp(catalog[i].id,id)){
        if(strcmp(catalog[i].raw,raw?raw:"")){overflow=1;fprintf(stderr,"FP_DEVCMD_ID_COLLISION id=%s\n",id);}
        return NULL;
    }
    if(catalog_count==MAX_ENTRIES){overflow=1;return NULL;}
    if(catalog_count==catalog_capacity){size_t n=catalog_capacity?catalog_capacity*2:256;
        debug_entry *next=realloc(catalog,n*sizeof(*next));if(!next){overflow=1;return NULL;}catalog=next;catalog_capacity=n;}
    debug_entry *e=&catalog[catalog_count++];memset(e,0,sizeof(*e));
    clean(e->id,sizeof(e->id),id);clean(e->name,sizeof(e->name),name);clean(e->raw,sizeof(e->raw),raw);
    e->kind=kind;e->value=value;e->safe=safe;e->definition=definition;return e;
}
static uint64_t hash_name(unsigned kind,const char *name){
    uint64_t h=UINT64_C(14695981039346656037)^kind;
    for(const unsigned char *p=(const unsigned char*)name;*p;++p){h^=*p;h*=UINT64_C(1099511628211);}return h;
}
/* Same category vectors and +18/+20 member lists consumed by original builders
 * 141A26500/141A25B00, 141A27710/141A26FE0 and InvokeEvent 14123E5E0.
 * Enumerate their union directly: building hidden native UI rows would mutate live UI state.
 * Dilemmas/events start with their name; polymorphic FrostpunkMessageEntry instead
 * has Name at +18 and GUID at +20 (RTTI registration 141883EB0). Reading its +0
 * would read shared vtable code bytes as text and collapse hundreds of messages. */
static void categories(uint64_t table,unsigned kind,const char *prefix){
    uint64_t groups=rd64(GVA(table));unsigned count=rd32(GVA(table+8));if(count>4096||(!groups&&count)){overflow=1;return;}
    for(unsigned i=0;i<count;++i){uint64_t group=rd64(groups+8ull*i);if(!group)continue;
        uint64_t items=rd64(group+0x18);unsigned n=rd32(group+0x20);if(n>MAX_ENTRIES||(!items&&n)){overflow=1;continue;}
        for(unsigned j=0;j<n;++j){uint64_t def=rd64(items+8ull*j);if(!def)continue;
            uint64_t text=rd64(def+(kind==MESSAGE?0x18:0));
            const char *raw=text?(const char*)(uintptr_t)text:"";size_t length=strnlen(raw,256);char readable[256];
            if(kind==MESSAGE){
                if(!length){snprintf(readable,sizeof(readable),"[%016llx%016llx]",(unsigned long long)rd64(def+0x20),(unsigned long long)rd64(def+0x28));raw=readable;}
                else if(length>=256){clean(readable,sizeof(readable),raw);raw=readable;}
            }else if(!length||length>=256){overflow=1;continue;}
            char id[64],name[TEXT_SIZE+256+3];const char *tag=kind==DILEMMA?"dilemma":kind==EVENT?"event":"message";
            if(kind==MESSAGE){
                unsigned alias=0;for(size_t k=0;k<catalog_count;++k)
                    if(catalog[k].kind==MESSAGE&&catalog[k].definition==def){alias=1;break;}
                if(alias)continue;
                uint64_t a=rd64(def+0x20),b=rd64(def+0x28);
                if(a||b)snprintf(id,sizeof(id),"message.%016llx%016llx",(unsigned long long)a,(unsigned long long)b);
                else snprintf(id,sizeof(id),"message.%016llx.%04x.%04x",(unsigned long long)hash_name(kind,raw),i,j);
                /* Duplicate names or even duplicate/missing GUIDs must not hide distinct
                 * definitions. The original category/member coordinates are a stable tie-break. */
                for(size_t k=0;k<catalog_count;++k)if(!strcmp(catalog[k].id,id)){
                    size_t used=strlen(id);snprintf(id+used,sizeof(id)-used,".%04x.%04x",i,j);break;}
            }else snprintf(id,sizeof(id),"%s.%016llx",tag,(unsigned long long)hash_name(kind,raw));
            snprintf(name,sizeof(name),"%s: %s",prefix,kind==MESSAGE&&!length?id:raw);add(id,name,raw,kind,0,0,def);
        }
    }
}
static void serialize(void){
    size_t capacity=4096+COUNT(debug_words)*640+catalog_count*448;char *next=malloc(capacity);if(!next){fprintf(stderr,"FP_DEVCMD_SNAPSHOT allocation_failed=1\n");return;}
    size_t n=(size_t)snprintf(next,capacity,"%llu\n",(unsigned long long)atomic_load(&epoch));
    for(size_t i=0;i<COUNT(debug_words);++i)n+=(size_t)snprintf(next+n,capacity-n,"T\t%s\t%s\n",debug_words[i].key,words[i]);
    for(size_t i=0;i<catalog_count;++i){debug_entry *e=&catalog[i];
        n+=(size_t)snprintf(next+n,capacity-n,"C\t%s\t%u\t%u\t%u\t%s\n",e->id,e->safe,e->state,e->kind,e->name);}
    n+=(size_t)snprintf(next+n,capacity-n,"X\t%u\n",overflow);
    pthread_mutex_lock(&mutex);free(wire);wire=next;wire_size=n+1;pthread_mutex_unlock(&mutex);
}
static void rebuild(CPU *cpu){
    catalog_count=0;overflow=0;
    for(size_t i=0;i<COUNT(debug_words);++i)translate(cpu,debug_words[i].key,debug_words[i].fallback,words[i],sizeof(words[i]));
    fprintf(stderr,"FP_DEVCMD_TEXT title=%s safe=%s unsafe=%s hint=%s\n",word("Title"),word("Safe"),word("Unsafe"),word("Hint"));
    uint64_t system=rd64(GVA(0x143FBD7A8));unsigned enabled=system?rd32(system+0x68):0;
    for(size_t i=0;i<COUNT(debug_flags);++i){const debug_flag *f=&debug_flags[i];char id[64];snprintf(id,sizeof(id),"flag.%08x",f->mask);
        debug_entry *e=add(id,word(f->key),f->key,FLAG,(unsigned)i,f->safe,0);
        if(e){unsigned on=(enabled&f->mask)==f->mask;e->state=f->kind==2?on:f->kind==1?(on?3:2):2;}}
    const char *keys[]={"ChangeWeather","RevealSites","UnhideSites","Colder","Warmer"};
    const char *ids[]={"action.weather","action.reveal_sites","action.unhide_sites","action.colder","action.warmer"};
    for(unsigned i=0;i<5;++i)add(ids[i],word(keys[i]),keys[i],ACTION,i,0,0);
    add("original",word("Original"),"Original",ORIGINAL,0,0,0);
    categories(UINT64_C(0x143FC4870),DILEMMA,word("Dilemmas"));
    categories(UINT64_C(0x143FC8C68),EVENT,word("Events"));
    categories(UINT64_C(0x143FCA428),MESSAGE,word("Messages"));
    unsigned counts[6]={0};for(size_t i=0;i<catalog_count;++i)++counts[catalog[i].kind];
    fprintf(stderr,"FP_DEVCMD_CATALOG epoch=%llu total=%zu flags=%u actions=%u dilemmas=%u events=%u messages=%u original=%u incomplete=%u\n",
        (unsigned long long)atomic_load(&epoch),catalog_count,counts[0],counts[1],counts[2],counts[3],counts[4],counts[5],overflow);
    serialize();dirty=0;
}
EXPORT unsigned frostpunk_debug_state(void){return atomic_load(&public_state);}
EXPORT void frostpunk_debug_modal(int visible){atomic_store(&modal,visible!=0);}
EXPORT size_t frostpunk_debug_snapshot(char *out,size_t capacity){
    pthread_mutex_lock(&mutex);size_t need=wire_size;
    if(out&&need&&capacity>=need)memcpy(out,wire,need);
    pthread_mutex_unlock(&mutex);return need;
}
EXPORT int frostpunk_debug_submit(const char *id,uint64_t requested_epoch){
    if(!id||!*id||strnlen(id,64)>=64||(atomic_load(&public_state)&3)!=3)return 0;
    pthread_mutex_lock(&mutex);int ok=requested_epoch==atomic_load(&epoch)&&queue_count<QUEUE_SIZE;
    if(ok){debug_request *r=&queue[queue_count++];clean(r->id,sizeof(r->id),id);r->epoch=requested_epoch;}
    pthread_mutex_unlock(&mutex);return ok;
}
void fp_debug_reset(void){
    atomic_store(&public_state,0);atomic_store(&modal,0);atomic_fetch_add(&epoch,1);
    pthread_mutex_lock(&mutex);queue_count=0;free(wire);wire=NULL;wire_size=0;pthread_mutex_unlock(&mutex);
    owner=0;ready_since=0;dirty=1;catalog_count=0;
}
static void reveal_sites(CPU *cpu){
    uint64_t world=rd64(GVA(0x143FF5C38));if(!world)return;
    uint64_t list=rd64(world+0x2060);unsigned n=rd32(world+0x2068);if(n>65536||(!list&&n))return;
    for(unsigned i=0;i<n;++i){uint64_t site=rd64(list+8ull*i);if(!site)continue;
        if(!(invoke(cpu,UINT64_C(0x141727190),world,site,0,0)&255u)){
            invoke(cpu,UINT64_C(0x141728740),world,site,0,0);invoke(cpu,UINT64_C(0x141724BB0),world,site,0,0);}}
    invoke(cpu,UINT64_C(0x141A1D910),owner,0,0,0);
}
static int execute(CPU *cpu,const debug_entry *e){
    if(e->kind==FLAG){const debug_flag *f=&debug_flags[e->value];uint64_t system=rd64(GVA(0x143FBD7A8));if(!system)return 0;
        unsigned on=(rd32(system+0x68)&f->mask)==f->mask;
        if(f->kind==2)invoke(cpu,on?UINT64_C(0x1411BA660):UINT64_C(0x1411BA770),system,f->mask,0,0);
        else if(f->kind==0){invoke(cpu,UINT64_C(0x1411BA660),system,f->mask,0,0);invoke(cpu,UINT64_C(0x1411BA770),system,f->mask,0,0);}
        else if(!on)invoke(cpu,UINT64_C(0x1411BA770),system,f->mask,0,0);
    }else if(e->kind==ORIGINAL)fp_mobile_debug_menu_request();
    else if(e->kind==ACTION){
        uint64_t event=(cpu->rsp-4096)&~UINT64_C(15);memset((void*)(uintptr_t)event,0,32);
        if(e->value==0)invoke(cpu,UINT64_C(0x141A1D740),owner,event,0,0);
        else if(e->value==1)reveal_sites(cpu);
        else if(e->value==2)invoke(cpu,UINT64_C(0x141A1D910),owner,event,0,0);
        else{wr64(event+0x18,e->value==4);invoke(cpu,UINT64_C(0x141A1D5F0),owner,event,0,0);}
    }else if(e->kind==MESSAGE){uint64_t event=(cpu->rsp-4096)&~UINT64_C(15);memset((void*)(uintptr_t)event,0,32);wr64(event+0x18,e->definition);
        invoke(cpu,UINT64_C(0x141A27920),owner,event,0,0);
    }else{
        win64_region_add((uintptr_t)e->raw,sizeof(e->raw),0);
        invoke(cpu,e->kind==DILEMMA?UINT64_C(0x14123CD10):UINT64_C(0x14123E5E0),(uintptr_t)e->raw,0,0,0);
        win64_region_remove((uintptr_t)e->raw);
    }
    return 1;
}
static void properties(void){
#ifdef __ANDROID__
    static uint64_t next;static char previous[PROP_VALUE_MAX],listed[PROP_VALUE_MAX];char value[PROP_VALUE_MAX]={0};
    uint64_t now=milliseconds();if(now<next)return;next=now+250;
    __system_property_get("debug.fp.devcmd",value);
    if(strcmp(value,previous)){
        if(*value){int ok=frostpunk_debug_submit(value,atomic_load(&epoch));fprintf(stderr,"FP_DEVCMD_PROPERTY id=%s queued=%d\n",value,ok);}
        snprintf(previous,sizeof(previous),"%s",value);
    }
    __system_property_get("debug.fp.devcmd_list",value);
    if(strcmp(value,listed)){
        if(!strcmp(value,"1")){for(size_t i=0;i<catalog_count;++i)fprintf(stderr,"FP_DEVCMD id=%s safety=%s name=%s\n",catalog[i].id,catalog[i].safe?"safe":"unsafe",catalog[i].name);
            fprintf(stderr,"FP_DEVCMD_LIST total=%zu epoch=%llu incomplete=%u\n",catalog_count,(unsigned long long)atomic_load(&epoch),overflow);}
        snprintf(listed,sizeof(listed),"%s",value);
    }
#endif
}
void fp_debug_tick(CPU *cpu,uint64_t panels,int gameplay_ready){
    if(owner!=panels){fp_debug_reset();owner=panels;}
    unsigned enabled=fp_port_setting_get(FP_SETTING_DEBUG_MENU)!=0;uint64_t now=milliseconds();
    if(!enabled||!gameplay_ready)ready_since=0;else if(!ready_since)ready_since=now;
    unsigned ready=ready_since&&now-ready_since>=200;
    atomic_store(&public_state,(enabled?1u:0u)|(ready?2u:0u)|(atomic_load(&modal)?4u:0u));
    if(!enabled){pthread_mutex_lock(&mutex);queue_count=0;pthread_mutex_unlock(&mutex);atomic_store(&modal,0);return;}
    if(!ready)return;
    uint64_t loc=rd64(GVA(0x142983988)),config=rd64(GVA(0x142985AB0));
    uint64_t stamp[4]={loc,loc?rd64(loc+0x90):0,loc?rd64(loc+0x98):0,config?rd64(config+0x40):0};
    if(memcmp(stamp,language_stamp,sizeof(stamp))){memcpy(language_stamp,stamp,sizeof(stamp));dirty=1;}
    uint64_t cheats=rd64(GVA(0x143FBD7A8));unsigned mask=cheats?rd32(cheats+0x68):0;
    if(mask!=previous_mask){previous_mask=mask;dirty=1;}
    if(dirty)rebuild(cpu);
    properties();
    debug_request r;int have=0;
    pthread_mutex_lock(&mutex);
    if(queue_count){r=queue[0];memmove(queue,queue+1,(--queue_count)*sizeof(*queue));have=1;}
    pthread_mutex_unlock(&mutex);
    if(!have||r.epoch!=atomic_load(&epoch))return;
    if(!strcmp(r.id,"refresh")){dirty=1;return;}
    debug_entry selected;int found=0;
    for(size_t i=0;i<catalog_count;++i)if(!strcmp(catalog[i].id,r.id)){selected=catalog[i];found=1;break;}
    int ok=found&&execute(cpu,&selected);
    fprintf(stderr,"FP_DEVCMD_RESULT id=%s epoch=%llu dispatched=%d\n",r.id,(unsigned long long)r.epoch,ok);
    if(ok)dirty=1;
}
