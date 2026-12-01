/* Included by the host runtime. Guest SoundMemoryPool payload only; descriptors live elsewhere.
 * Caller runs at the scene checkpoint on the game/render thread, outside GPU/upload locks.
 * Allocation/free use the same guest critical section (pool+8 -> EnterCriticalSection).
 * Pool creation/destruction belong to startup/shutdown on the game thread, outside this hook. */
#pragma once
#include <sys/mman.h>
#include "win64_threads.h"

typedef struct fp_sound_span { uint64_t begin, end; } fp_sound_span;
static uint64_t fp_sound_u64(uint64_t p) { uint64_t n; memcpy(&n,win64_pointer(p,8,0),8); return n; }
static uint32_t fp_sound_u32(uint64_t p) { uint32_t n; memcpy(&n,win64_pointer(p,4,0),4); return n; }
static unsigned fp_sound_u8(uint64_t p) { unsigned char n; memcpy(&n,win64_pointer(p,1,0),1); return n; }
static int fp_sound_span_compare(const void *a,const void *b) {
    uint64_t x=((const fp_sound_span *)a)->begin,y=((const fp_sound_span *)b)->begin;
    return x<y?-1:x>y;
}
static void fp_sound_pool_trim(uint64_t pool,int trim) {
    CPU lock={0}; lock.rcx=pool+8;
    // Try-lock avoids adding a scene-entry wait or a lock-order dependency on a loader thread.
    if(!win64_threads_call(&lock,"TryEnterCriticalSection")||!lock.rax) {
        fprintf(stderr,"FP_SOUND_POOL_TRIM enabled=%d status=busy pages_released=0\n",trim); return;
    }
    uint64_t base=fp_sound_u64(pool+0x30),capacity=fp_sound_u32(pool+0x38);
    uint64_t free_bytes=0,largest=0,eligible=0,resident=0,released=0,failed=0,residency_failures=0;
    size_t count=0; const size_t limit=65536;
    fp_sound_span *spans=NULL;
    int valid=base&&capacity==UINT64_C(512)*1024*1024&&base<=UINT64_MAX-capacity;
    long page_value=sysconf(_SC_PAGESIZE);
    if(page_value<=0||(page_value&(page_value-1)))valid=0;
    uint64_t page=page_value>0?(uint64_t)page_value:4096;
    if(valid)spans=malloc(limit*sizeof(*spans));
    if(!spans)valid=0;
    uint64_t previous=0,node=valid?fp_sound_u64(pool+0x58):0;
    while(valid&&node) {
        if(count==limit||fp_sound_u8(node+0x10)!=1||fp_sound_u64(node+0x28)!=previous) {valid=0;break;}
        uint64_t offset=fp_sound_u32(node+8),size=fp_sound_u32(node+0xc);
        if(!size||offset>capacity||size>capacity-offset||free_bytes>capacity-size) {valid=0;break;}
        spans[count++]=(fp_sound_span){base+offset,base+offset+size};
        free_bytes+=size; if(size>largest)largest=size;
        previous=node;node=fp_sound_u64(node+0x30);
    }
    // Validate the complete snapshot before issuing the first destructive advice.
    if(valid) {
        qsort(spans,count,sizeof(*spans),fp_sound_span_compare);
        for(size_t i=1;i<count;++i)if(spans[i].begin<spans[i-1].end){valid=0;break;}
    }
    if(valid)for(size_t i=0;i<count;++i) {
        uint64_t begin=(spans[i].begin+page-1)&~(page-1),end=spans[i].end&~(page-1);
        if(end<=begin)continue;
        eligible+=(end-begin)/page;
        // mincore queries residency without faulting discarded payload back in.
        unsigned char residency[4096];
        for(uint64_t at=begin;at<end;) {
            uint64_t n=(end-at)/page;if(n>sizeof(residency))n=sizeof(residency);
            if(!mincore((void *)(uintptr_t)at,(size_t)(n*page),residency)) {
                for(size_t r=0;r<n;++r)resident+=(residency[r]&1)!=0;
            } else ++residency_failures;
            at+=n*page;
        }
        if(trim) {
            if(!madvise((void *)(uintptr_t)begin,(size_t)(end-begin),MADV_DONTNEED))released+=(end-begin)/page;
            else ++failed;
        }
    }
    free(spans);
    lock.rcx=pool+8;win64_threads_call(&lock,"LeaveCriticalSection");
    fprintf(stderr,"FP_SOUND_POOL_TRIM enabled=%d status=%s capacity=%llu free_bytes=%llu live_bytes=%llu chunks=%zu largest=%llu page_size=%llu eligible_pages=%llu resident_pages=%llu pages_released=%llu failed_spans=%llu residency_failures=%llu\n",
        trim,valid?"ok":"invalid",(unsigned long long)capacity,(unsigned long long)free_bytes,
        (unsigned long long)(capacity>=free_bytes?capacity-free_bytes:0),count,(unsigned long long)largest,
        (unsigned long long)page,(unsigned long long)eligible,(unsigned long long)resident,
        (unsigned long long)released,(unsigned long long)failed,(unsigned long long)residency_failures);
}
