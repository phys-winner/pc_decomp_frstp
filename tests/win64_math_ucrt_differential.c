#include <windows.h>
#include <stdio.h>
#include <immintrin.h>
#undef small
#ifndef F2B_MATH_SOURCE
#define F2B_MATH_SOURCE "../android/host/win64_math.c"
#endif
#include F2B_MATH_SOURCE
static int guest_errno;
void win64_stdio_set_errno(int v){guest_errno=v;}
uint64_t win64_math_error_handler(void){return 0;}
void *win64_pointer(uint64_t a,size_t b,int c){return(void*)(uintptr_t)a;}
static uint64_t rng=0x1de4eed123456789ULL;
static uint64_t rnd(void){rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;return rng;}
static uint64_t order(uint64_t x,unsigned wide){uint64_t sign=wide?0x8000000000000000ULL:0x80000000ULL;return x&sign?~x& (wide?UINT64_MAX:UINT32_MAX):x|sign;}
int main(int argc,char**argv){SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);_set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);if(argc<2)return 2;const char*name=argv[1];size_t len=strlen(name);unsigned wide=name[len-1]!='f';if(!strcmp(name,"_fdclass")||!strcmp(name,"_fdsign")||!strcmp(name,"_fdtest"))wide=0;if(!strcmp(name,"_hypot"))wide=1;
HMODULE h=LoadLibraryA("ucrtbase.dll");void*function=(void*)GetProcAddress(h,name);int*(*enative)(void)=(void*)GetProcAddress(h,"_errno");if(!function){printf("MISSING %s\n",name);return 3;}
unsigned integer=!strcmp(name,"lroundf")||!strcmp(name,"lrintf")||!strcmp(name,"_fdclass")||!strcmp(name,"_dclass")||!strcmp(name,"_fdsign")||!strcmp(name,"_dsign")||!strcmp(name,"_fdtest");
unsigned ptr=!strncmp(name,"modf",4)||!strncmp(name,"frexp",5),expn=!strncmp(name,"ldexp",5),binary=!strncmp(name,"pow",3)||!strncmp(name,"atan2",5)||!strncmp(name,"fmod",4)||strstr(name,"hypot")||!strcmp(name,"copysign");
uint64_t edge[]={0,0x8000000000000000ULL,0x7ff0000000000000ULL,0xfff0000000000000ULL,0x7ff8000000000123ULL,0x7ff0000000000001ULL,1,0x8000000000000001ULL,0x0010000000000000ULL,0x3ff0000000000000ULL,0xbff0000000000000ULL,0x3fe0000000000000ULL,0x7fefffffffffffffULL,0x4000000000000000ULL};
uint32_t edgef[]={0,0x80000000,0x7f800000,0xff800000,0x7fc00123,0x7f800001,1,0x80000001,0x00800000,0x3f800000,0xbf800000,0x3f000000,0x7f7fffff,0x40000000};
unsigned hostbad=0;unsigned bad=0,ebad=0,sbad=0,nfbad=0,pbad=0,signbad=0;uint64_t maxulp=0;
unsigned limit=argc>2?1:220000;
unsigned selected_mode=getenv("F2B_MODE")?(unsigned)strtoul(getenv("F2B_MODE"),0,0):0;
/* First 200000 random raw pairs plus a full edge Cartesian product and
 * independent small/medium/range-boundary inputs. Oracle values are untouched. */
const double focus[]={-1075,-1074,-1024,-1022,-746,-745.1332191019411,-745,-744,-710,-709,-150,-149,-126,-100,-90,-89,-88,-32,-20,-10,-6,-5,-3,-2,-1.5,-1,-0.5,-0.25,-0.00006103515625,0,0.00006103515625,0.25,0.5,0.75,0.99900001287460327,1,1.5,2,3,5,6,9,10,20,32,88,89,90,100,126,127,128,709,709.782712893384,710,745,746,1024,1074,1075};

for(unsigned i=0;i<limit;i++){CPU c={0};uint64_t x=rnd(),y=rnd();
if(i>=200000&&i<200196){x=wide?edge[(i-200000)/14]:edgef[(i-200000)/14];y=wide?edge[(i-200000)%14]:edgef[(i-200000)%14];}
else if(i>=200196){
 unsigned j=i-200196, count=(unsigned)(sizeof(focus)/sizeof(*focus));
 double a=focus[(j/3)%count],b=focus[(j/(3*count))%count];
 if(wide){memcpy(&x,&a,8);memcpy(&y,&b,8);}else{float fa=(float)a,fb=(float)b;uint32_t ax,by;memcpy(&ax,&fa,4);memcpy(&by,&fb,4);x=ax;y=by;}
 if(j%3==0&&x)x--;else if(j%3==2)x++;
 if(i>=215000){double a=(double)(int32_t)(uint32_t)rnd()/21474836.48;
  if(wide)memcpy(&x,&a,8);else{float fa=(float)a;uint32_t ax;memcpy(&ax,&fa,4);x=ax;}}
}if(argc>2)x=_strtoui64(argv[2],0,16);if(argc>3)y=_strtoui64(argv[3],0,16);if(!wide){x=(uint32_t)x;y=(uint32_t)y;}
unsigned mode=selected_mode,csr=0x1f80|((mode&3)<<13)|((mode&4)?64:0)|((mode&8)?32768:0);if(argc>4)csr=(unsigned)strtoul(argv[4],0,16);if(getenv("F2B_STICKY"))csr|=(unsigned)strtoul(getenv("F2B_STICKY"),0,0)&63u;c.mxcsr=csr;c.xmm[0].u64[0]=x;c.xmm[1].u64[0]=y;uint64_t po=0xccccccccccccccccULL,no=po;int exponent=(int)(y%2201)-1100;c.rdx=ptr?(uint64_t)(uintptr_t)&po:(uint32_t)exponent;
uint64_t nb=0;int ne;_mm_setcsr(csr);*enative()=1379;
if(!strcmp(name,"nan")){double z=((double(*)(const char*))function)("123");memcpy(&nb,&z,8);}
else if(integer){
 if(wide){double a;memcpy(&a,&x,8);nb=!strcmp(name,"_dclass")?(uint32_t)(int)((short(*)(double))function)(a):(uint32_t)((int(*)(double))function)(a);}
 else{float a;uint32_t lo=(uint32_t)x;memcpy(&a,&lo,4);nb=!strcmp(name,"_fdtest")?(uint32_t)(int)((short(*)(float*))function)(&a):!strcmp(name,"_fdclass")?(uint32_t)(int)((short(*)(float))function)(a):(uint32_t)((int(*)(float))function)(a);}
}else
if(wide){double a,b,z;memcpy(&a,&x,8);memcpy(&b,&y,8);if(ptr){if(!strncmp(name,"frexp",5))z=((double(*)(double,int*))function)(a,(int*)&no);else z=((double(*)(double,double*))function)(a,(double*)&no);}else if(expn)z=((double(*)(double,int))function)(a,exponent);else if(binary)z=((double(*)(double,double))function)(a,b);else z=((double(*)(double))function)(a);memcpy(&nb,&z,8);}
else{float a,b,z;uint32_t lo=(uint32_t)x,ly=(uint32_t)y;memcpy(&a,&lo,4);memcpy(&b,&ly,4);if(ptr){if(!strncmp(name,"frexp",5))z=((float(*)(float,int*))function)(a,(int*)&no);else z=((float(*)(float,float*))function)(a,(float*)&no);}else if(expn)z=((float(*)(float,int))function)(a,exponent);else if(binary)z=((float(*)(float,float))function)(a,b);else z=((float(*)(float))function)(a);memcpy(&lo,&z,4);nb=lo;}
ne=*enative();unsigned ns=_mm_getcsr()&63;_mm_setcsr(0x1f80);guest_errno=1379;uint32_t pointed=(uint32_t)x;if(!strcmp(name,"_fdtest"))c.rcx=(uint64_t)(uintptr_t)&pointed;errno=2468;int accepted=win64_math_call(&c,name);unsigned host_csr=_mm_getcsr();if(host_csr!=0x1f80u||errno!=2468){if(!hostbad)fprintf(stderr,"FIRST_HOST_STATE %s csr=%x errno=%d\n",name,host_csr,errno);hostbad++;}_mm_setcsr(0x1f80);if(!accepted){printf("UNIMPLEMENTED %s\n",name);return bad?1:0;}
uint64_t pb=integer?(uint32_t)c.rax:wide?c.xmm[0].u64[0]:c.xmm[0].u32[0];unsigned different=pb!=nb,ed=ne!=guest_errno,sd=ns!=(c.mxcsr&63),pd=ptr&&memcmp(&po,&no,(!wide||!strncmp(name,"frexp",5))?4:8);uint64_t inf=wide?0x7ff0000000000000ULL:0x7f800000,sign=wide?0x8000000000000000ULL:0x80000000;unsigned nf=((pb&~sign)>=inf)!=((nb&~sign)>=inf)||((pb&~sign)>=inf&&(nb&~sign)>=inf&&pb!=nb)||((pb&~sign)==0&&(nb&~sign)==0&&pb!=nb);
if((pb&~sign)<inf&&(nb&~sign)<inf){uint64_t a=order(pb,wide),b=order(nb,wide),u=a>b?a-b:b-a;if(u>maxulp)maxulp=u;}
if(different||ed||sd||pd){if(!bad||getenv("P2_ALL"))printf("FIRST %s x=%016llx y=%016llx csr=%04x native=%016llx port=%016llx errno=%d/%d status=%02x/%02x ptr=%016llx/%016llx\n",name,(unsigned long long)x,(unsigned long long)y,csr,(unsigned long long)nb,(unsigned long long)pb,ne,guest_errno,ns,c.mxcsr&63,(unsigned long long)no,(unsigned long long)po);bad++;ebad+=ed;sbad+=sd;nfbad+=nf;pbad+=pd;signbad+=!!((pb^nb)&sign);}
}printf("RESULT %s %u %u maxULP=%llu errno=%u status=%u nonfinite_sign=%u pointer=%u sign=%u host=%u\n",name,limit,bad,(unsigned long long)maxulp,ebad,sbad,nfbad,pbad,signbad,hostbad);return bad||hostbad?1:0;}
