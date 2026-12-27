/* Exercise the production parser and all four consumers' mask projections. */
#include <assert.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint64_t now_ns;
static uint64_t monotonic_ns(void){return now_ns;}
#ifdef __ANDROID__
#define PROP_VALUE_MAX 92
static const char *property;
static unsigned reads;
static int __system_property_get(const char *name,char *value){
    assert(!strcmp(name,"debug.fp.ui_fix"));++reads;
    strcpy(value,property?property:"");return (int)strlen(value);
}
#endif
#include "../android/host/mobile_ui_fix.inc"
static void set_mask(const char *value){
#ifdef __ANDROID__
    property=value;
#else
    if(value)assert(!setenv("debug.fp.ui_fix",value,1));
    else assert(!unsetenv("debug.fp.ui_fix"));
#endif
}
static const unsigned general[]={1,2,4,8,0x10};
static const unsigned review[]={0x200,0x400,0x800,0x1000,0x2000,0x10000,0x40000};
static const unsigned law[]={0x100,0x4000,0x200000,0x1000000};
static const unsigned selection[]={0x8000,0x20000,0x80000,0x20000000,0x40000000};
static const unsigned followup[]={0x20,0x40};
static void check(uint64_t disabled){
    assert(phone_ui_disabled()==disabled);
    unsigned g=phone_ui_general_enabled(),r=phone_review_mask();
    for(unsigned i=0;i<5;++i)assert(!!(g&(1u<<i))==!(disabled&general[i]));
    for(unsigned i=0;i<7;++i)assert(!!(r&(1u<<i))==!(disabled&review[i]));
    for(unsigned i=0;i<4;++i)assert(phone_ui_fix(law[i])==!(disabled&law[i]));
    for(unsigned i=0;i<5;++i)assert(!(selection_fix_disabled()&selection[i])==!(disabled&selection[i]));
    for(unsigned i=0;i<2;++i)assert(phone_ui_fix(followup[i])==!(disabled&followup[i]));
}
int main(void){
    set_mask(NULL);check(0); /* first poll also works at monotonic zero */
    set_mask("10");now_ns=499999999;check(0); /* same shared cached snapshot */
    now_ns=500000000;check(0x10);
#ifdef __ANDROID__
    assert(reads==2); /* consumers never re-read within a polling window */
#endif
    const char *defaults[]={NULL,"","0","0x0","garbage","10x","-1","+1","10000000000000000","ffffffffffffffffffffffff"};
    for(unsigned i=0;i<sizeof(defaults)/sizeof(*defaults);++i){
        set_mask(defaults[i]);now_ns+=500000000;check(0);
    }
    unsigned bits[23],count=0,all=0;
#define ADD(group) for(unsigned i=0;i<sizeof(group)/sizeof(*group);++i){assert(!(all&group[i]));all|=group[i];bits[count++]=group[i];}
    ADD(general);ADD(review);ADD(law);ADD(selection);ADD(followup);
    assert(count==23);
    for(unsigned i=0;i<count;++i){
        char value[32];snprintf(value,sizeof(value),"%x",bits[i]);
        set_mask(value);now_ns+=500000000;check(bits[i]);
        /* check() verifies every other fix stays enabled across all groups. */
        set_mask("");now_ns+=500000000;check(0);
    }
    char value[32];snprintf(value,sizeof(value),"0x%x",all);
    set_mask(value);now_ns+=500000000;check(all);
    set_mask("ffffffff");now_ns+=500000000;check(UINT32_MAX);
    snprintf(value,sizeof(value),"%" PRIx64,PHONE_TECH_CARD_TOP);
    set_mask(value);now_ns+=500000000;check(PHONE_TECH_CARD_TOP);
    assert(!phone_ui_fix(PHONE_TECH_CARD_TOP));
    /* Held during one of our passes: no new value, then the changed property is seen again. */
    phone_ui_held=1;set_mask("10");now_ns+=500000000;check(PHONE_TECH_CARD_TOP);
    phone_ui_held=0;check(0x10);
    puts("PASS: shared UI disable parser, 23 independent fixes, defaults, malformed values, polling, restore, combined mask");
}
