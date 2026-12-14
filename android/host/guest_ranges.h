/* Owned exact-address reservations. Never replace an unrelated host mapping. */
#pragma once
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct { uintptr_t base; size_t size; int owned, claimed; } fp_guest_range;

static inline void fp_range_report(uintptr_t base, size_t size, char *out, size_t capacity) {
    if (!capacity) return;
    int n=snprintf(out,capacity,"guest range 0x%llx-0x%llx errno=%d; overlapping /proc/self/maps:\n",
                   (unsigned long long)base,(unsigned long long)(base+size),errno);
    size_t used=n<0?0:((size_t)n<capacity?(size_t)n:capacity-1);
    FILE *f=fopen("/proc/self/maps","r");
    if (!f) { snprintf(out+used,capacity-used,"unavailable errno=%d",errno); return; }
    char line[1024];
    while (fgets(line,sizeof(line),f)) {
        unsigned long long low,high;
        if (sscanf(line,"%llx-%llx",&low,&high)!=2 || low>=base+size || high<=base) continue;
        size_t length=strlen(line);
        if (length>=capacity-used) { snprintf(out+used,capacity-used,"[maps truncated]\n"); break; }
        memcpy(out+used,line,length+1); used+=length;
    }
    fclose(f);
}

static inline int fp_range_reserve(fp_guest_range *r) {
    if (r->owned) return 1;
    int flags=MAP_PRIVATE|MAP_ANONYMOUS|MAP_NORESERVE;
    void *wanted=(void *)r->base;
    void *p=mmap(wanted,r->size,PROT_NONE,flags,-1,0);
    if (p!=wanted) {
        if (p!=MAP_FAILED) munmap(p,r->size);
        /* Old kernels ignore this flag: equality is required on both attempts. */
        p=mmap(wanted,r->size,PROT_NONE,flags|0x100000,-1,0);
        if (p!=wanted) {
            if (p!=MAP_FAILED) munmap(p,r->size);
            errno=EEXIST; return 0;
        }
    }
    r->owned=1; return 1;
}

static inline void *fp_range_claim(fp_guest_range *r, uintptr_t base, size_t size,
                                   char *error, size_t capacity) {
    size_t page=(size_t)sysconf(_SC_PAGESIZE);
    if (base!=r->base || !size || size>r->size || size>SIZE_MAX-(page-1) || r->claimed) {
        errno=EINVAL; fp_range_report(base,size,error,capacity); return MAP_FAILED;
    }
    size=(size+page-1)&~(page-1);
    if (!fp_range_reserve(r)) { fp_range_report(base,size,error,capacity); return MAP_FAILED; }
    void *p=mmap((void *)base,size,PROT_READ|PROT_WRITE,
                 MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0);
    if (p==MAP_FAILED) { fp_range_report(base,size,error,capacity); return p; }
    r->claimed=1; return p;
}

/* The main image's supported envelope matches bootstrap MAX_IMAGE. The unused
 * tail stays PROT_NONE; no driver/allocator can take it between reserve and claim.
 * msvcp140 geometry is checked against its generated identity by dependencies.c. */
#define FP_GUEST_RANGES {{UINT64_C(0x140000000),0x10000000u,0,0}, \
                         {UINT64_C(0x1a0000000),0xa0000u,0,0}}

void *fp_app_claim_guest_range(uintptr_t base, size_t size, char *error, size_t capacity)
    __attribute__((weak,visibility("default")));

void *fp_claim_guest_range(uintptr_t base, size_t size, char *error, size_t capacity);
