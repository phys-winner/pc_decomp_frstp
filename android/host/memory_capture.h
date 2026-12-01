#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Bounded /proc parser: fixed storage, no allocation proportional to map count. */
enum { FP_MEM_MALLOC, FP_MEM_ANON, FP_MEM_ARCHIVE, FP_MEM_ELF, FP_MEM_GPU, FP_MEM_STACK, FP_MEM_OTHER, FP_MEM_KINDS, FP_MEM_TOP=24 };
typedef struct { uint64_t rss,pss,anonymous,swap,swap_pss; } fp_mem_totals; /* Kernel values are KiB. */
typedef struct { uint64_t begin,end; fp_mem_totals bytes; unsigned has_rss; char name[256]; } fp_mem_mapping;
typedef struct { fp_mem_totals kinds[FP_MEM_KINDS]; fp_mem_mapping top[FP_MEM_TOP]; unsigned maps,rss_fields; } fp_mem_snapshot;
static inline unsigned fp_mem_kind(const char* name) {
    if(strstr(name,"/dev/mali")||strstr(name,"dmabuf")||strstr(name,"/dev/kgsl"))return FP_MEM_GPU;
    if(strstr(name,"scudo")||strstr(name,"libc_malloc")||!strcmp(name,"[heap]"))return FP_MEM_MALLOC;
    if(strstr(name,"[stack"))return FP_MEM_STACK;
    if(!*name||!strncmp(name,"[anon",5))return FP_MEM_ANON;
    if(strstr(name,".dat")||strstr(name,".idx"))return FP_MEM_ARCHIVE;
    if(strstr(name,".so"))return FP_MEM_ELF;
    return FP_MEM_OTHER;
}
static inline void fp_mem_finish_mapping(fp_mem_snapshot* s,const fp_mem_mapping* m) {
    if(!m->end)return;
    fp_mem_totals* t=&s->kinds[fp_mem_kind(m->name)];
    t->rss+=m->bytes.rss;t->pss+=m->bytes.pss;t->anonymous+=m->bytes.anonymous;
    t->swap+=m->bytes.swap;t->swap_pss+=m->bytes.swap_pss;++s->maps;s->rss_fields+=m->has_rss;
    uint64_t rank=m->has_rss?m->bytes.rss:m->bytes.pss;
    for(unsigned i=0;i<FP_MEM_TOP;++i)if(rank>(s->top[i].has_rss?s->top[i].bytes.rss:s->top[i].bytes.pss)){
        memmove(s->top+i+1,s->top+i,(FP_MEM_TOP-i-1)*sizeof(*s->top));s->top[i]=*m;break;
    }
}
static inline void fp_mem_parse_smaps(FILE* input,FILE* raw,fp_mem_snapshot* snapshot) {
    memset(snapshot,0,sizeof(*snapshot));fp_mem_mapping current={0};char line[2048];size_t copied=0;
    while(fgets(line,sizeof(line),input)){
        if(raw&&copied<16u*1024*1024){size_t n=strlen(line),left=16u*1024*1024-copied;if(n>left)n=left;fwrite(line,1,n,raw);copied+=n;}
        unsigned long long begin,end,offset,inode,value;char perms[5];int at=0;
        if(sscanf(line,"%llx-%llx %4s %llx %*s %llu %n",&begin,&end,perms,&offset,&inode,&at)==5&&at>0){
            fp_mem_finish_mapping(snapshot,&current);memset(&current,0,sizeof(current));current.begin=begin;current.end=end;
            const char* name=line+at;while(*name==' ')++name;
            size_t n=strcspn(name,"\r\n");if(n>=sizeof(current.name))n=sizeof(current.name)-1;
            memcpy(current.name,name,n);current.name[n]=0;
        } else if(sscanf(line,"Rss: %llu",&value)==1){current.bytes.rss=value;current.has_rss=1;}
        else if(sscanf(line,"Pss: %llu",&value)==1)current.bytes.pss=value;
        else if(sscanf(line,"Anonymous: %llu",&value)==1)current.bytes.anonymous=value;
        else if(sscanf(line,"Swap: %llu",&value)==1)current.bytes.swap=value;
        else if(sscanf(line,"SwapPss: %llu",&value)==1)current.bytes.swap_pss=value;
    }
    fp_mem_finish_mapping(snapshot,&current);
}
