#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <signal.h>
#include <setjmp.h>
#include <immintrin.h>
#include "cpu64.h"
static int fault;
void frostpunk_unsupported(uint64_t pc,const char *text) { (void)pc;(void)text;fault=1; }
static uint64_t rng=UINT64_C(0x9e3779b97f4a7c15);
static uint64_t random64(void) { rng^=rng<<13;rng^=rng>>7;return rng^=rng<<17; }
static sigjmp_buf escape;
static void on_fpe(int sig) { (void)sig;siglongjmp(escape,1); }
#define REF(op) do { if(reg) { __asm__ volatile(op " %2" : "+a"(lo), "+d"(hi) : "c"(d) : "cc"); } \
                    else { __asm__ volatile(op " %2" : "+a"(lo), "+d"(hi) : "m"(d) : "cc"); } } while(0)
static int reference(uint64_t *a,uint64_t *h,uint64_t d,unsigned bytes,int sign,int reg) {
    uint64_t lo=*a,hi=*h;
    if(sigsetjmp(escape,1))return 1;
    /* Explicit suffix and width-specific operands prevent widening. */
    if(sign) {
        switch(bytes) {
        case 1: { uint8_t d8=d; if(reg)__asm__ volatile("idivb %2":"+a"(lo),"+d"(hi):"c"(d8):"cc");else __asm__ volatile("idivb %2":"+a"(lo),"+d"(hi):"m"(d8):"cc");break; }
        case 2: { uint16_t d16=d;if(reg)__asm__ volatile("idivw %2":"+a"(lo),"+d"(hi):"c"(d16):"cc");else __asm__ volatile("idivw %2":"+a"(lo),"+d"(hi):"m"(d16):"cc");break; }
        case 4: { uint32_t d32=d;if(reg)__asm__ volatile("idivl %2":"+a"(lo),"+d"(hi):"c"(d32):"cc");else __asm__ volatile("idivl %2":"+a"(lo),"+d"(hi):"m"(d32):"cc");break; }
        default:REF("idivq");break;
        }
    } else {
        switch(bytes) {
        case 1: { uint8_t d8=d;if(reg)__asm__ volatile("divb %2":"+a"(lo),"+d"(hi):"c"(d8):"cc");else __asm__ volatile("divb %2":"+a"(lo),"+d"(hi):"m"(d8):"cc");break; }
        case 2: { uint16_t d16=d;if(reg)__asm__ volatile("divw %2":"+a"(lo),"+d"(hi):"c"(d16):"cc");else __asm__ volatile("divw %2":"+a"(lo),"+d"(hi):"m"(d16):"cc");break; }
        case 4: { uint32_t d32=d;if(reg)__asm__ volatile("divl %2":"+a"(lo),"+d"(hi):"c"(d32):"cc");else __asm__ volatile("divl %2":"+a"(lo),"+d"(hi):"m"(d32):"cc");break; }
        default:REF("divq");break;
        }
    }
    *a=lo;*h=hi;return 0;
}
#include "lifted_cases.inc"
#include "emitted_cases.inc"
static void emitted_division(void) {
    unsigned count=0;
    for(unsigned t=0;t<sizeof(emitted_cases)/sizeof(*emitted_cases);t++)for(unsigned i=0;i<4000;i++) {
        CPU c={0};c.rax=random64();c.rdx=i%3?random64():0;
        c.r8=random64();c.r9=random64();c.rbx=random64();c.rcx=random64();
        c.rsi=random64();c.rdi=random64();c.rbp=random64();c.rsp=random64();
        c.r10=random64();c.r11=random64();c.r12=random64();c.r13=random64();c.r14=random64();c.r15=random64();
        uint64_t memory=random64();emitted_cases[t].setup(&c,&memory);
        if(i==0)emitted_cases[t].set(&c,&memory,0);
        if(i==1&&emitted_cases[t].sign) {
            unsigned bits=emitted_cases[t].bytes*8;
            uint64_t mask=UINT64_MAX>>(64-bits);
            c.rax=(UINT64_C(1)<<(bits-1))|~mask;c.rdx=UINT64_MAX;
            emitted_cases[t].set(&c,&memory,UINT64_MAX);
        }
        uint64_t d=emitted_cases[t].divisor(&c),a=c.rax,h=c.rdx;CPU before=c;
        int want=reference(&a,&h,d,emitted_cases[t].bytes,emitted_cases[t].sign,0);fault=0;
        emitted_cases[t].fn(&c);assert(fault==want);
        if(i==0||(i==1&&emitted_cases[t].sign))assert(fault);
        if(fault)assert(!memcmp(&c,&before,sizeof c));else assert(c.rax==a&&c.rdx==h);
        ++count;
    }
    printf("EMITTED_DIV_IDIV PASS cases=%u literal production statements zero/INT_MIN/-1\n",count);
}
static void lifted_division(void) {
    unsigned count=0;
    for(unsigned t=0;t<sizeof(lifted_cases)/sizeof(*lifted_cases);t++)for(unsigned i=0;i<4000;i++) {
        CPU c={0};c.rax=random64();c.rdx=i%3?random64():0;c.rsp=random64();
        uint64_t memory=i%5?random64():0;c.rcx=(uintptr_t)&memory;
        unsigned b=lifted_cases[t].bytes,operand=lifted_cases[t].operand;
        uint64_t d=operand==0?c.rax:operand==1?c.rdx:operand==2?(b==1?(uint8_t)(c.rax>>8):c.rsp):memory;
        CPU before=c;uint64_t a=c.rax,h=c.rdx;
        int want=reference(&a,&h,d,b,lifted_cases[t].sign,operand!=3);fault=0;
        lifted_cases[t].fn(&c);assert(fault==want);
        if(fault)assert(!memcmp(&c,&before,sizeof c));else assert(c.rax==a&&c.rdx==h);
        ++count;
    }
    printf("LIFTED_DIV_IDIV PASS cases=%u accumulator/high/AH/memory aliases\n",count);
}
static void division(void) {
    signal(SIGFPE,on_fpe);
    CPU regression={0};regression.rax=UINT64_MAX;fault=0;
    frostpunk_divide(&regression,2,8,1,0x123);
    assert(!fault&&regression.rax==INT64_MAX&&regression.rdx==1);
    for(unsigned bytes=1;bytes<=8;bytes*=2)for(unsigned reg=0;reg<2;reg++) {
        unsigned bits=bytes*8;uint64_t mask=UINT64_MAX>>(64-bits);
        CPU c={0};c.rax=(UINT64_C(1)<<(bits-1))|~mask;c.rdx=UINT64_MAX;
        CPU before=c;uint64_t a=c.rax,h=c.rdx;
        assert(reference(&a,&h,UINT64_MAX,bytes,1,reg)==1);
        fault=0;frostpunk_divide(&c,UINT64_MAX,bytes,1,0x123);
        assert(fault&&!memcmp(&c,&before,sizeof c));
    }
    puts("INT_MIN_NEG1 PASS cases=8 widths=8/16/32/64 register/memory sign-extended");
    const uint64_t edges[]={0,1,2,127,128,255,256,32767,32768,65535,65536,
        0x7fffffff,0x80000000,0xffffffff,UINT64_C(0x100000000),INT64_MAX,
        UINT64_C(0x8000000000000000),UINT64_MAX};
    unsigned faults=0,count=0;
    for(unsigned b=1;b<=8;b*=2)for(unsigned sign=0;sign<2;sign++)
    for(unsigned reg=0;reg<2;reg++)for(unsigned i=0;i<24000;i++) {
        CPU c={0};uint64_t d;
        if(i<324) {c.rax=edges[i%18];c.rdx=edges[i/18];d=edges[i*7%18];}
        else {c.rax=random64();c.rdx=random64();d=random64();
            if(i%3==0)c.rdx=sign&&(c.rax>>63)?UINT64_MAX:0;}
        /* Aliased divisors are snapshotted from pre-instruction state. */
        if(i%7==0)d=c.rax;if(i%11==0)d=c.rdx;if(b==1&&i%13==0)d=(uint8_t)(c.rax>>8);
        CPU before=c;uint64_t a=c.rax,h=c.rdx;
        int want=reference(&a,&h,d,b,sign,reg);fault=0;
        frostpunk_divide(&c,d,b,sign,0x123);
        assert(fault==want);
        if(fault){assert(!memcmp(&c,&before,sizeof c));++faults;}
        else assert(c.rax==a&&c.rdx==h);
        ++count;
    }
    printf("DIV_IDIV PASS cases=%u faults=%u all-widths register/memory alias snapshots\n",count,faults);
}
static void conversions(void) {
    CPU regression={0};regression.mxcsr=0x3f80;
    assert(frostpunk_cvt_integer(&regression,1.75,64)==1);
    const uint64_t edges[]={0,UINT64_C(0x8000000000000000),1,UINT64_C(0x8000000000000001),
        UINT64_C(0x3fe0000000000000),UINT64_C(0xbfe0000000000000),UINT64_C(0x3ffc000000000000),
        UINT64_C(0xbffc000000000000),UINT64_C(0x7ff0000000000000),UINT64_C(0x7ff8000012345678),
        UINT64_C(0x41e0000000000000),UINT64_C(0xc1e0000000000000),UINT64_C(0x43e0000000000000),
        UINT64_C(0xc3e0000000000000),UINT64_C(0x43dfffffffffffff)};
    unsigned count=0;
    for(unsigned rc=0;rc<4;rc++)for(unsigned i=0;i<30000;i++) {
        CPU c={0};c.mxcsr=0x1f80|(rc<<13);
        XMM a;a.u64[0]=i<15?edges[i]:random64();a.u64[1]=random64();
        double d=a.f64[0];float f;uint32_t fb=(uint32_t)random64();memcpy(&f,&fb,4);
        int64_t w64;int32_t w32;__m128i wp,wd;
        _mm_setcsr(c.mxcsr);
        __asm__ volatile("cvtsd2si %1,%0":"=r"(w64):"x"(d));
        _mm_setcsr(0x1f80);assert(frostpunk_cvt_integer(&c,d,64)==(uint64_t)w64);++count;
        _mm_setcsr(0x1f80|(rc<<13));
        __asm__ volatile("cvtsd2si %1,%0":"=r"(w32):"x"(d));
        _mm_setcsr(0x1f80);assert((uint32_t)frostpunk_cvt_integer(&c,d,32)==(uint32_t)w32);++count;
        _mm_setcsr(0x1f80|(rc<<13));
        __asm__ volatile("cvtss2si %1,%0":"=r"(w64):"x"(f));
        _mm_setcsr(0x1f80);assert(frostpunk_cvt_integer(&c,f,64)==(uint64_t)w64);++count;
        _mm_setcsr(0x1f80|(rc<<13));
        __asm__ volatile("cvtss2si %1,%0":"=r"(w32):"x"(f));
        _mm_setcsr(0x1f80);assert((uint32_t)frostpunk_cvt_integer(&c,f,32)==(uint32_t)w32);++count;
        __m128 ps;__m128d pd;memcpy(&ps,&a,16);memcpy(&pd,&a,16);
        _mm_setcsr(0x1f80|(rc<<13));
        __asm__ volatile("cvtps2dq %1,%0":"=x"(wp):"x"(ps));
        __asm__ volatile("cvtpd2dq %1,%0":"=x"(wd):"x"(pd));
        _mm_setcsr(0x1f80);XMM xp,xd;memcpy(&xp,&wp,16);memcpy(&xd,&wd,16);
        for(unsigned j=0;j<4;j++)assert((uint32_t)frostpunk_cvt_integer(&c,a.f32[j],32)==xp.u32[j]);
        for(unsigned j=0;j<2;j++)assert((uint32_t)frostpunk_cvt_integer(&c,a.f64[j],32)==xd.u32[j]);
        assert(xd.u64[1]==0);count+=2;
        int64_t iv=(int64_t)random64();float wf;double wdouble;
        _mm_setcsr(0x1f80|(rc<<13));
        __asm__ volatile("cvtsi2ss %1,%0":"=x"(wf):"r"(iv));
        __asm__ volatile("cvtsi2sd %1,%0":"=x"(wdouble):"r"(iv));
        _mm_setcsr(0x1f80);float got=frostpunk_cvt_to_float(&c,iv);double gd=frostpunk_cvt_to_double(&c,iv);
        assert(!memcmp(&got,&wf,4)&&!memcmp(&gd,&wdouble,8));count+=2;
    }
    printf("CVT PASS cases=%u RC=nearest/down/up/zero host=nearest integer-indefinite\n",count);
}
static void popcount(void) {
    for(unsigned i=0;i<100000;i++) {
        uint64_t v=i?random64():0,w;unsigned long flags;
        __asm__ volatile("popcnt %2,%0; pushfq; popq %1":"=r"(w),"=r"(flags):"r"(v):"cc");
        assert(frostpunk_popcount(v)==w);
        assert(((flags>>6)&1)==(v==0));assert(!(flags&0x895));
        for(unsigned j=0;j<3;j++) {
            CPU c;memset(&c,0xa5,sizeof c);c.rcx=v;uint64_t before=c.rax;
            lifted_popcnt[j](&c);
            unsigned bits=j==0?64:j==1?32:16;
            uint64_t mask=UINT64_MAX>>(64-bits),source=v&mask;
            uint64_t count=frostpunk_popcount(source);
            assert(c.rax==(bits==16?((before&~mask)|count):count));
            assert(c.zf==(source==0)&&!c.cf&&!c.of&&!c.sf&&!c.af&&!c.pf);
        }
    }
    puts("POPCNT PASS native=100000 lifted=300000 result/ZF/cleared-flags partial-registers");
}
static void daz_conversions(void) {
    static const uint32_t edges[]={0,1,0x80000001,0x007fffff,0x807fffff,0x00800000,
        0x3f000000,0xbf000000,0x3fc00000,0x7f800000,0x7fc00000,0x7f800001};
    unsigned count=0;
    for(unsigned rc=0;rc<4;rc++)for(unsigned daz=0;daz<2;daz++)
    for(unsigned host=0;host<2;host++)for(unsigned i=0;i<1000;i++) {
        unsigned guest=0x1f80|(rc<<13)|(daz?64:0);
        CPU c={0};c.mxcsr=guest;
        for(unsigned lane=0;lane<4;lane++)c.xmm[0].u32[lane]=i<12?edges[(i+lane)%12]:(uint32_t)random64();
        c.xmm[1]=c.xmm[0];__m128 source;memcpy(&source,&c.xmm[0],16);
        __m128i wp;int32_t w32;int64_t w64;float f;memcpy(&f,&c.xmm[1].u32[0],4);
        _mm_setcsr(guest);__asm__ volatile("cvtps2dq %1,%0":"=x"(wp):"x"(source));
        unsigned packed_status=_mm_getcsr();XMM want;memcpy(&want,&wp,16);
        _mm_setcsr(0x1f80|(host?0x8040:0));lifted_packed_self(&c);
        assert(!memcmp(&want,&c.xmm[0],16)&&c.mxcsr==packed_status);
        unsigned unchanged=_mm_getcsr();assert(unchanged==(0x1f80|(host?0x8040:0)));++count;
        _mm_setcsr(guest);__asm__ volatile("cvtss2si %1,%0":"=r"(w32):"x"(f));
        unsigned status32=_mm_getcsr();c.mxcsr=guest;
        _mm_setcsr(0x1f80|(host?0x8040:0));lifted_cvtss32(&c);
        assert(c.rax==(uint32_t)w32&&c.mxcsr==status32);++count;
        _mm_setcsr(guest);__asm__ volatile("cvtss2si %1,%0":"=r"(w64):"x"(f));
        unsigned status64=_mm_getcsr();c.mxcsr=guest;
        _mm_setcsr(0x1f80|(host?0x8040:0));lifted_cvtss64(&c);
        assert(c.rax==(uint64_t)w64&&c.mxcsr==status64);++count;
    }
    CPU c={0};c.mxcsr=0x5fc0;c.xmm[1].u32[0]=1;_mm_setcsr(0x1f80);
    lifted_cvtss32(&c);assert(c.rax==0);
    c.mxcsr=0x5f80;c.xmm[1].u32[0]=1;_mm_setcsr(0x9fc0);
    lifted_cvtss32(&c);assert(c.rax==1);_mm_setcsr(0x1f80);
    printf("DAZ_CVT PASS cases=%u guest RC/DAZ vs host DAZ/FTZ scalar32/64 packed self-alias status\n",count);
}
static void unaligned_memory(void) {
    unsigned divides=0,converts=0;
    _Alignas(16) unsigned char storage[32];
    for(unsigned t=0;t<sizeof(unaligned_cases)/sizeof(*unaligned_cases);t++)
    for(unsigned offset=1;offset<8;offset+=2)for(unsigned i=0;i<2000;i++) {
        CPU c={0};c.rax=random64();c.rdx=i%3?random64():0;c.rcx=(uintptr_t)(storage+offset)-1;
        uint64_t d=i?random64():0;memcpy(storage+offset,&d,unaligned_cases[t].bytes);
        CPU before=c;uint64_t a=c.rax,h=c.rdx;
        int want=reference(&a,&h,d,unaligned_cases[t].bytes,unaligned_cases[t].sign,0);fault=0;
        unaligned_cases[t].fn(&c);assert(fault==want);
        if(fault)assert(!memcmp(&c,&before,sizeof c));else assert(c.rax==a&&c.rdx==h);
        ++divides;
    }
    for(unsigned offset=1;offset<8;offset+=2)for(unsigned rc=0;rc<4;rc++)
    for(unsigned daz=0;daz<2;daz++)for(unsigned i=0;i<2000;i++) {
        uint32_t raw=i?(uint32_t)random64():1;float input;memcpy(&input,&raw,4);memcpy(storage+offset,&raw,4);
        unsigned guest=0x1f80|(rc<<13)|(daz?64:0);int32_t w32;int64_t w64;
        _mm_setcsr(guest);__asm__ volatile("cvtss2si %1,%0":"=r"(w32):"x"(input));unsigned status32=_mm_getcsr();
        _mm_setcsr(guest);__asm__ volatile("cvtss2si %1,%0":"=r"(w64):"x"(input));unsigned status64=_mm_getcsr();
        CPU c={0};c.rcx=(uintptr_t)(storage+offset)-1;c.mxcsr=guest;
        _mm_setcsr(0x9fc0);unaligned_cvt32(&c);assert(c.rax==(uint32_t)w32&&c.mxcsr==status32);
        c.mxcsr=guest;unaligned_cvt64(&c);assert(c.rax==(uint64_t)w64&&c.mxcsr==status64);converts+=2;
    }
    _mm_setcsr(0x1f80);
    printf("UNALIGNED PASS DIV/IDIV=%u CVTSS2SI=%u offsets=1/3/5/7\n",divides,converts);
}
static void address_size(void) {
    CPU c={0};c.rcx=UINT64_C(0xdeadbeefffffffff);
    assert(wrapped_address(&c)==0&&wrapped_segment_offset(&c)==0);
    assert(wrapped_eip_address(&c)==UINT64_C(0x80001009));
    for(unsigned i=0;i<10000;i++) {
        c.rcx=random64();c.rdx=random64();
        assert(wrapped_address(&c)==(uint32_t)(c.rcx+1));
        assert(wrapped_index_address(&c)==(uint32_t)((uint64_t)(uint32_t)c.rcx+(uint64_t)(uint32_t)c.rdx*4+1));
    }
    puts("ADDR32 PASS cases=20003 base/index/EIP/segment-offset wrap");
}
int main(void) {division();lifted_division();emitted_division();unaligned_memory();address_size();conversions();daz_conversions();popcount();return 0;}
