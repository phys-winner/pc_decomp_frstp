#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/mman.h>
#include "win64_threads.h"
static pthread_mutex_t pool_mutex=PTHREAD_MUTEX_INITIALIZER;
static int locked=0,force_busy=0;
void *win64_pointer(uint64_t address,size_t bytes,int writable){(void)bytes;(void)writable;assert(locked);return (void *)(uintptr_t)address;}
int win64_threads_call(CPU *c,const char *name){
    if(!strcmp(name,"TryEnterCriticalSection")){
        if(force_busy){c->rax=0;return 1;}
        assert(!locked);assert(!pthread_mutex_trylock(&pool_mutex));locked=1;c->rax=1;return 1;
    }
    assert(!strcmp(name,"LeaveCriticalSection")&&locked);locked=0;assert(!pthread_mutex_unlock(&pool_mutex));return 1;
}
#include "sound_pool_trim.h"
static void put64(unsigned char *p,uint64_t v){memcpy(p,&v,8);}
static void put32(unsigned char *p,uint32_t v){memcpy(p,&v,4);}
int main(void){
    size_t page=(size_t)sysconf(_SC_PAGESIZE),capacity=512u*1024*1024;
    unsigned char *mapping=mmap(NULL,capacity+page,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(mapping!=MAP_FAILED);
    unsigned char pool[0x68]={0},a[0x38]={0},b[0x38]={0};
    // Deliberately unaligned malloc payload; redzone, free-chunk edge bytes and live
    // neighbor bytes must survive. Only mapping+2*page and +3*page are fully free.
    unsigned char *base=mapping+19;
    memset(mapping,0x7b,6*page);
    put64(pool+0x30,(uintptr_t)base);put32(pool+0x38,capacity);put64(pool+0x58,(uintptr_t)a);
    put32(a+8,(uint32_t)(page+3));put32(a+0xc,(uint32_t)(3*page-8));a[0x10]=1;
    put64(a+0x30,(uintptr_t)b);put64(b+0x28,(uintptr_t)a);
    put32(b+8,(uint32_t)(5*page));put32(b+0xc,21);b[0x10]=1;
    fp_sound_pool_trim((uintptr_t)pool,0);
    for(size_t i=0;i<6*page;++i)assert(mapping[i]==0x7b);
    force_busy=1;fp_sound_pool_trim((uintptr_t)pool,1);force_busy=0;
    for(size_t i=0;i<6*page;++i)assert(mapping[i]==0x7b);
    // Bad tail: validation must finish before any preceding free chunk is discarded.
    b[0x10]=0;fp_sound_pool_trim((uintptr_t)pool,1);b[0x10]=1;
    for(size_t i=0;i<6*page;++i)assert(mapping[i]==0x7b);
    fp_sound_pool_trim((uintptr_t)pool,1);
    for(size_t i=0;i<6*page;++i)assert(mapping[i]==(i>=2*page&&i<4*page?0:0x7b));
    assert(!locked);
    // Free payload has no preserved-content contract: next allocation writes new bytes.
    memset(mapping+2*page,0x42,2*page);
    for(size_t i=2*page;i<4*page;++i)assert(mapping[i]==0x42);
    // Detect a cyclic free list / invalid predecessor without advising anything.
    put64(b+0x30,(uintptr_t)a);fp_sound_pool_trim((uintptr_t)pool,1);
    for(size_t i=2*page;i<4*page;++i)assert(mapping[i]==0x42);
    assert(!munmap(mapping,capacity+page));
    puts("PASS sound trim: same lock, busy skip, off switch, invalid snapshot atomicity, page edges/live bytes, DONTNEED zero/read/write reuse, cycle rejection");
}
