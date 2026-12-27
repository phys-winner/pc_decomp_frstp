/* debug.fp.ui_fix: ONE hexadecimal DISABLE mask. Unset/empty/0 (and malformed
 * values) enable all fixes. Polled on the game thread at most every 500 ms.
 * Globally unique bits; this table supersedes the old g*-report enable masks:
 * 0x00000001 general loading spinner; 0x00000002 settings label centering;
 * 0x00000004 save ink; 0x00000008 construction; 0x00000010 Q26 hover;
 * 0x00000020 Q15 all-column measured header fit; 0x00000040 Q23 text dim panel;
 * 0x00000200 readability Q4; 0x00000400 Q11; 0x00000800 Q22;
 * 0x00001000 readability Q29; 0x00002000 Q15; 0x00010000 Q23;
 * 0x00040000 readability Q28;
 * Preserved law/selection assignments:
 * 0x00000100 photo Q8; 0x00004000 law Q14; 0x00200000 signing Q21;
 * 0x01000000 technology Q24;
 * 0x00008000 selection Q16; 0x00020000 Q18; 0x00080000 Q20;
 * 0x20000000 selection Q30; 0x40000000 Q31.
 * Private local enable masks below are projections, never property parsers. */
#include <errno.h>
#include <limits.h>
/* UI200 batch A uses bits above 31; keep the existing hexadecimal property. */
#define PHONE_A_U05 UINT64_C(0x80)
#define PHONE_A_U07 UINT64_C(0x100000)
#define PHONE_A_U08 UINT64_C(0x400000)
#define PHONE_A_U11 UINT64_C(0x800000)
#define PHONE_A_U12 UINT64_C(0x2000000)
/* 0x04000000 retired: keep the original building efficiency gauge and label. */
#define PHONE_A_U19 UINT64_C(0x8000000)
#define PHONE_A_U20 UINT64_C(0x10000000)
#define PHONE_A_U21 UINT64_C(0x80000000)
/* 0x100000000 retired: nonmodal newsflashes no longer hide objectives. */
#define PHONE_A_U28 UINT64_C(0x200000000)
#define PHONE_A_U29 UINT64_C(0x400000000)
/* UI200 construction tabs and two-line item captions (U17/U18). */
#define PHONE_BUILD_TABS UINT64_C(0x800000000)
/* Fixed top/column centre for the complete technology description card. */
#define PHONE_TECH_CARD_TOP UINT64_C(0x100000000000)
/* UI200 confirmed single-tap targets; debug.fp.tap_snap=1 logs snapped taps. */
#define PHONE_TAP_SNAP UINT64_C(0x1000000000)
/* UI200 batch B: independent hexadecimal DISABLE bits, empty enables all.
 * U01 save metadata; U06 technology tier captions; U10 coal storage fraction;
 * U13 house residents; U16 automaton; U22 consumption; U25 citizen. */
#define PHONE_B_U01 UINT64_C(0x2000000000)
#define PHONE_B_U06 UINT64_C(0x4000000000)
#define PHONE_B_U10 UINT64_C(0x8000000000)
#define PHONE_B_U13 UINT64_C(0x10000000000)
#define PHONE_B_U16 UINT64_C(0x20000000000)
#define PHONE_B_U22 UINT64_C(0x40000000000)
#define PHONE_B_U25 UINT64_C(0x80000000000)
/* The interface passes ask for the mask several times per widget, thousands of times a frame. While a pass runs, the value
 * read at its start stays, so the clock is read once a pass and not once a question. */
static unsigned phone_ui_held;
static uint64_t phone_ui_disabled(void) {
    static uint64_t checked;
    static unsigned initialized;static uint64_t disabled;
    if(phone_ui_held&&initialized)return disabled;
    uint64_t now=monotonic_ns();
    if(!initialized||now-checked>=UINT64_C(500000000)){
#ifdef __ANDROID__
        char property[PROP_VALUE_MAX]={0};
        __system_property_get("debug.fp.ui_fix",property);
        const char *value=property;
#else
        const char *value=getenv("debug.fp.ui_fix");
#endif
        disabled=0;
        if(value&&*value){
            char *end=NULL;errno=0;
            unsigned long long parsed=strtoull(value,&end,16);
            if(*value!='-'&&*value!='+'&&end!=value&&!*end&&errno!=ERANGE)
                disabled=(uint64_t)parsed;
        }
        checked=now;initialized=1;
    }
    return disabled;
}
static unsigned phone_ui_fix(uint64_t bit){return !(phone_ui_disabled()&bit);}
static unsigned phone_ui_general_enabled(void){return ~phone_ui_disabled()&0x1fu;}
static unsigned phone_review_mask(void){
    static const unsigned bits[]={0x200u,0x400u,0x800u,0x1000u,0x2000u,0x10000u,0x40000u};
    unsigned disabled=phone_ui_disabled(),enabled=0;
    for(unsigned i=0;i<7;++i)if(!(disabled&bits[i]))enabled|=1u<<i;
    return enabled;
}
static unsigned selection_fix_disabled(void){return phone_ui_disabled();}
