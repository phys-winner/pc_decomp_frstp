#ifndef FROSTPUNK_INSTRUCTION_MATH_H
#define FROSTPUNK_INSTRUCTION_MATH_H

/* Unsigned magnitudes avoid signed MIN/-1 and signed shift UB. Snapshot the
 * divisor at the call site, before any destination write (including AH). */
static inline void frostpunk_divide(CPU *c, uint64_t divisor, unsigned bytes,
                                    unsigned sign, uint64_t pc) {
    unsigned bits=bytes*8;
    uint64_t mask=UINT64_MAX>>(64-bits), d=divisor&mask;
    uint64_t lo=c->rax&mask, hi=c->rdx&mask;
    if (bytes==1) hi=(c->rax>>8)&255;
    unsigned nn=sign && (hi>>(bits-1)), nd=sign && (d>>(bits-1));
    if (nn) { lo=(-lo)&mask; hi=(~hi+(lo==0))&mask; }
    if (nd) d=(-d)&mask;
    if (!d) { RECOMP_TODO(pc,"divide: #DE zero divisor"); return; }
    uint64_t q=0,r=0;
    if (bits<64) {
        uint64_t n=(hi<<bits)|lo; q=n/d; r=n%d;
    } else {
        if (hi>=d) { RECOMP_TODO(pc,"divide: #DE quotient overflow"); return; }
        if (!hi) { q=lo/d; r=lo%d; }
        else {
            r=hi;
            for (unsigned i=64;i--;) {
                unsigned carry=(unsigned)(r>>63);
                r=(r<<1)|((lo>>i)&1);
                if (carry || r>=d) { r-=d; q|=UINT64_C(1)<<i; }
            }
        }
    }
    uint64_t limit=sign ? ((UINT64_C(1)<<(bits-1))-(nn==nd)) : mask;
    if (q>limit) { RECOMP_TODO(pc,"divide: #DE quotient overflow"); return; }
    if (nn!=nd) q=-q;
    if (nn) r=-r;
    switch(bytes) {
    case 1: SET16(c->rax,((r&255)<<8)|(q&255)); break;
    case 2: SET16(c->rax,q); SET16(c->rdx,r); break;
    case 4: SET32(c->rax,q); SET32(c->rdx,r); break;
    default: c->rax=q; c->rdx=r; break;
    }
}
static inline unsigned frostpunk_popcount(uint64_t v) {
    v-=((v>>1)&UINT64_C(0x5555555555555555));
    v=(v&UINT64_C(0x3333333333333333))+((v>>2)&UINT64_C(0x3333333333333333));
    v=(v+(v>>4))&UINT64_C(0x0f0f0f0f0f0f0f0f);
    return (unsigned)((v*UINT64_C(0x0101010101010101))>>56);
}
/* RC=nearest is deliberately tested first; no host rounding mode is read or
 * changed. All FP/integer conversion is performed on IEEE encoding bits. */
static inline unsigned frostpunk_round_up(unsigned rc, unsigned neg, uint64_t base,
                                          uint64_t lost, uint64_t half) {
    if (!lost) return 0;
    if (rc==0) return lost>half || (lost==half && (base&1));
    return rc==1 ? neg : rc==2 ? !neg : 0;
}
static inline uint64_t frostpunk_cvt_integer_bits(CPU *c, uint64_t raw, unsigned bits) {
    unsigned neg=(unsigned)(raw>>63), exp=(unsigned)((raw>>52)&2047);
    uint64_t frac=raw&UINT64_C(0xfffffffffffff), mag=0, lost=0, half=1;
    int e=(int)exp-1023;
    unsigned rc=(c->mxcsr>>13)&3;
    if (exp==2047 || e>63) goto invalid;
    if (!exp && (c->mxcsr&64)) frac=0;
    if (e<0) {
        lost=exp||frac;
        /* Encode the relation to 0.5 without an FP comparison. */
        if (e==-1) { lost=frac ? 3 : 2; half=2; }
    } else {
        uint64_t mant=frac|UINT64_C(0x10000000000000);
        if (e>=52) mag=mant<<(e-52);
        else { unsigned shift=52-e; mag=mant>>shift;
            lost=mant&((UINT64_C(1)<<shift)-1); half=UINT64_C(1)<<(shift-1); }
    }
    if (frostpunk_round_up(rc,neg,mag,lost,half)) ++mag;
    if (mag>((UINT64_C(1)<<(bits-1))-(neg==0))) goto invalid;
    if (lost) c->mxcsr|=32;
    return neg ? -mag : mag;
invalid:
    c->mxcsr|=1; return UINT64_C(1)<<(bits-1);
}
static inline uint64_t frostpunk_cvt_integer(CPU *c, double v, unsigned bits) {
    uint64_t raw; memcpy(&raw,&v,8);
    return frostpunk_cvt_integer_bits(c,raw,bits);
}
/* Apply binary32 DAZ before any widening. Integer reconstruction also preserves
 * subnormals with guest DAZ disabled when host FPCR.FZ/DAZ is enabled. */
static inline uint64_t frostpunk_cvt_integer_f32_bits(CPU *c, uint32_t raw, unsigned bits) {
    uint64_t sign=(uint64_t)(raw>>31)<<63, wide;
    unsigned exp=(raw>>23)&255;
    uint32_t frac=raw&0x7fffff;
    if (!exp) {
        if (!frac || (c->mxcsr&64)) wide=sign;
        else {
            unsigned top=0;
            for (uint32_t t=frac;t>>=1;) ++top;
            wide=sign|((uint64_t)(top+874)<<52)|
                 (((uint64_t)frac<<(52-top))&UINT64_C(0xfffffffffffff));
        }
    } else if (exp==255) wide=sign|UINT64_C(0x7ff0000000000000)|((uint64_t)frac<<29);
    else wide=sign|((uint64_t)(exp+896)<<52)|((uint64_t)frac<<29);
    return frostpunk_cvt_integer_bits(c,wide,bits);
}
static inline uint64_t frostpunk_cvt_from_integer(CPU *c, int64_t value, unsigned precision,
                                                unsigned bias, unsigned signbit) {
    unsigned neg=value<0, e=0;
    uint64_t mag=neg ? -(uint64_t)value : (uint64_t)value;
    if (!mag) return 0;
    for (uint64_t t=mag;t>>=1;) ++e;
    uint64_t mant;
    if (e<precision) mant=mag<<(precision-1-e);
    else {
        unsigned shift=e-(precision-1);
        uint64_t lost=mag&((UINT64_C(1)<<shift)-1);
        mant=mag>>shift;
        if (frostpunk_round_up((c->mxcsr>>13)&3,neg,mant,lost,UINT64_C(1)<<(shift-1))) ++mant;
        if (lost) c->mxcsr|=32;
        if (mant==(UINT64_C(1)<<precision)) { mant>>=1; ++e; }
    }
    return ((uint64_t)neg<<signbit)|((uint64_t)(e+bias)<<(precision-1))|
           (mant&((UINT64_C(1)<<(precision-1))-1));
}
static inline float frostpunk_cvt_to_float(CPU *c, int64_t v) {
    uint32_t bits=(uint32_t)frostpunk_cvt_from_integer(c,v,24,127,31);
    float r; memcpy(&r,&bits,4); return r;
}
static inline double frostpunk_cvt_to_double(CPU *c, int64_t v) {
    uint64_t bits=frostpunk_cvt_from_integer(c,v,53,1023,63);
    double r; memcpy(&r,&bits,8); return r;
}
#endif
