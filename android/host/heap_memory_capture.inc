#include "native_worker.h"
/* Opt-in, in-process diagnostics: no root, ptrace or run-as access is required. */
#ifdef __ANDROID__
#include "memory_capture.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <dirent.h>
#ifndef FP_MEM_CAPTURE_PUBLIC_ROOT
#define FP_MEM_CAPTURE_PUBLIC_ROOT "/sdcard/Frostpunk"
#endif

enum { FP_HEAP_RECORDS=2048, FP_HEAP_TOP=24 };
typedef struct { uint64_t address,size,caller; } fp_heap_record;
static fp_heap_record fp_heap_records[FP_HEAP_RECORDS];
static pthread_mutex_t fp_heap_record_lock=PTHREAD_MUTEX_INITIALIZER;
static atomic_int fp_heap_capture_enabled;
static atomic_uint fp_heap_record_lost;
static _Thread_local uint64_t fp_heap_guest_caller;
static void fp_heap_record_change(uint64_t address,uint64_t size,int add) {
    if(!atomic_load_explicit(&fp_heap_capture_enabled,memory_order_relaxed)||size<(UINT64_C(1)<<20))return;
    pthread_mutex_lock(&fp_heap_record_lock);
    unsigned slot=FP_HEAP_RECORDS;
    for(unsigned i=0;i<FP_HEAP_RECORDS;++i){
        if(fp_heap_records[i].address==address){slot=i;break;}
        if(add&&!fp_heap_records[i].address&&slot==FP_HEAP_RECORDS)slot=i;
    }
    if(slot<FP_HEAP_RECORDS){
        if(add)fp_heap_records[slot]=(fp_heap_record){address,size,fp_heap_guest_caller};
        else memset(fp_heap_records+slot,0,sizeof(*fp_heap_records));
    } else if(add)atomic_fetch_add_explicit(&fp_heap_record_lost,1,memory_order_relaxed);
    pthread_mutex_unlock(&fp_heap_record_lock);
}
static uint64_t fp_heap_caller_enter(CPU* c) {
    if(!atomic_load_explicit(&fp_heap_capture_enabled,memory_order_relaxed))return UINT64_MAX;
    uint64_t old=fp_heap_guest_caller;
    fp_heap_guest_caller=rd64(c->rsp);
    return old;
}
static void fp_heap_caller_leave(uint64_t previous){if(previous!=UINT64_MAX)fp_heap_guest_caller=previous;}
static FILE* fp_mem_create(const char* directory,unsigned sample,const char* suffix) {
    char path[1024];
    if(snprintf(path,sizeof(path),"%s/%02u-%s",directory,sample,suffix)>=(int)sizeof(path))return NULL;
    int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
    if(fd<0)return NULL;
    FILE* f=fdopen(fd,"w");if(!f)close(fd);return f;
}
static void fp_mem_copy_proc(const char* source,FILE* output) {
    if(!output)return;
    FILE* input=fopen(source,"re");
    if(input){char block[4096];size_t n,total=0;while(total<256u*1024&&(n=fread(block,1,sizeof(block),input))){fwrite(block,1,n,output);total+=n;}fclose(input);}
    else fprintf(output,"UNAVAILABLE errno=%d\n",errno);
    fclose(output);
}
static void fp_mem_gpu_fds(FILE* output) {
    if(!output)return;
    DIR* directory=opendir("/proc/self/fd");unsigned count=0;
    if(directory){struct dirent* entry;while(count<64&&(entry=readdir(directory))){
        if(entry->d_name[0]<'0'||entry->d_name[0]>'9')continue;
        char path[512],target[1024];snprintf(path,sizeof(path),"/proc/self/fd/%s",entry->d_name);
        ssize_t n=readlink(path,target,sizeof(target)-1);if(n<0)continue;target[n]=0;
        if(!strstr(target,"/dev/mali")&&!strstr(target,"/dev/dri/")&&!strstr(target,"/dev/kgsl")&&!strstr(target,"dmabuf")&&!strstr(target,".dat")&&!strstr(target,".idx"))continue;
        ++count;fprintf(output,"FD name=%s target=%s\n",entry->d_name,target);
        snprintf(path,sizeof(path),"/proc/self/fdinfo/%s",entry->d_name);FILE* input=fopen(path,"re");
        if(input){char data[4096];size_t got,total=0;while(total<16384&&(got=fread(data,1,sizeof(data),input))){fwrite(data,1,got,output);total+=got;}fclose(input);}
        else fprintf(output,"UNAVAILABLE errno=%d\n",errno);
    }closedir(directory);}else fprintf(output,"UNAVAILABLE errno=%d\n",errno);
    fclose(output);
}
static void fp_mem_capture_sample(const char* directory,unsigned request,unsigned sample) {
    struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
    fp_mem_copy_proc("/proc/self/status",fp_mem_create(directory,sample,"status.txt"));
    fp_heap_record records[FP_HEAP_RECORDS],top[FP_HEAP_TOP]={0};uint64_t tracked=0;
    pthread_mutex_lock(&fp_heap_record_lock);
    memcpy(records,fp_heap_records,sizeof(records));
    uint64_t live_kib=atomic_load_explicit(&heap_live_bytes,memory_order_relaxed)>>10;
    pthread_mutex_unlock(&fp_heap_record_lock);
    FILE* allocations=fp_mem_create(directory,sample,"hle-large.txt");
    for(unsigned i=0;i<FP_HEAP_RECORDS;++i){fp_heap_record r=records[i];tracked+=r.size;
        if(allocations&&r.size)fprintf(allocations,"size_bytes=%llu size_kib=%llu address=%llx guest_return=%llx\n",(unsigned long long)r.size,(unsigned long long)(r.size>>10),(unsigned long long)r.address,(unsigned long long)r.caller);
        for(unsigned j=0;j<FP_HEAP_TOP;++j)if(r.size>top[j].size){memmove(top+j+1,top+j,(FP_HEAP_TOP-j-1)*sizeof(*top));top[j]=r;break;}}
    if(allocations)fclose(allocations);
    fprintf(stderr,"FP_MEM_CAPTURE_BEGIN request=%u sample=%u hle_live_kib=%llu large_tracked_kib=%llu\n",request,sample,
        (unsigned long long)live_kib,(unsigned long long)(tracked>>10));fflush(stderr);
    fp_mem_snapshot snap;FILE* input=fopen("/proc/self/smaps","re");int smaps_error=input?0:errno;
    memset(&snap,0,sizeof(snap));
    if(input){FILE* raw=sample==0||sample==2||sample==4?fp_mem_create(directory,sample,"smaps.txt"):NULL;
        fp_mem_parse_smaps(input,raw,&snap);fclose(input);if(raw)fclose(raw);}
    fp_mem_copy_proc("/proc/self/smaps_rollup",fp_mem_create(directory,sample,"rollup.txt"));
    if(sample==0)fp_mem_copy_proc("/proc/self/maps",fp_mem_create(directory,sample,"maps.txt"));
    FILE* summary=fp_mem_create(directory,sample,"summary.txt");
    if(summary){
        struct mallinfo2 info=mallinfo2();
        fprintf(summary,"MALLINFO allocated_kib=%llu mapped_kib=%llu overlap_do_not_sum=1\n",(unsigned long long)(info.uordblks>>10),(unsigned long long)(info.hblkhd>>10));
        fprintf(summary,"request=%u sample=%u t_ns=%llu maps=%u rss_fields=%u smaps_errno=%d hle_live_kib=%llu large_tracked_kib=%llu lost=%u\n",request,sample,
            (unsigned long long)((uint64_t)ts.tv_sec*1000000000u+ts.tv_nsec),snap.maps,snap.rss_fields,smaps_error,
            (unsigned long long)live_kib,(unsigned long long)(tracked>>10),atomic_load(&fp_heap_record_lost));
        const char* names[]={"malloc","anon","archive","elf","gpu_mapped","stack","other"};
        for(unsigned i=0;i<FP_MEM_KINDS;++i){fp_mem_totals* t=&snap.kinds[i];
            fprintf(summary,"MAP_CLASS name=%s rss_kib=%llu pss_kib=%llu anonymous_kib=%llu swap_kib=%llu swap_pss_kib=%llu\n",names[i],
                (unsigned long long)t->rss,(unsigned long long)t->pss,(unsigned long long)t->anonymous,(unsigned long long)t->swap,(unsigned long long)t->swap_pss);}
        for(unsigned i=0;i<FP_MEM_TOP&&snap.top[i].end;++i){fp_mem_mapping* m=snap.top+i;
            fprintf(summary,"TOP_MAP rss_kib=%llu pss_kib=%llu rank=%s anonymous_kib=%llu range=%llx-%llx name=%s\n",(unsigned long long)m->bytes.rss,
                (unsigned long long)m->bytes.pss,m->has_rss?"rss":"pss_fallback",(unsigned long long)m->bytes.anonymous,(unsigned long long)m->begin,(unsigned long long)m->end,m->name);}
        for(unsigned i=0;i<FP_HEAP_TOP&&top[i].size;++i)fprintf(summary,"TOP_HLE size_kib=%llu address=%llx guest_return=%llx\n",
            (unsigned long long)(top[i].size>>10),(unsigned long long)top[i].address,(unsigned long long)top[i].caller);
        fclose(summary);
    }
    fp_mem_gpu_fds(fp_mem_create(directory,sample,"gpu-fdinfo.txt"));
    fprintf(stderr,"FP_MEM_CAPTURE request=%u sample=%u maps=%u rss_fields=%u smaps_errno=%d hle_live_kib=%llu large_tracked_kib=%llu largest_hle_kib=%llu\n",
        request,sample,snap.maps,snap.rss_fields,smaps_error,(unsigned long long)live_kib,(unsigned long long)(tracked>>10),(unsigned long long)(top[0].size>>10));
    for(unsigned i=0;i<FP_MEM_KINDS;++i)fprintf(stderr,"FP_MEM_CLASS request=%u sample=%u kind=%u rss_kib=%llu anonymous_kib=%llu swap_kib=%llu\n",
        request,sample,i,(unsigned long long)snap.kinds[i].rss,(unsigned long long)snap.kinds[i].anonymous,(unsigned long long)snap.kinds[i].swap);
    unsigned count=sample==0||sample==2||sample==4?FP_MEM_TOP:4;
    for(unsigned i=0;i<count&&snap.top[i].end;++i)fprintf(stderr,"FP_MEM_MAP request=%u sample=%u rss_kib=%llu pss_kib=%llu rank=%s range=%llx-%llx name=%s\n",
        request,sample,(unsigned long long)snap.top[i].bytes.rss,(unsigned long long)snap.top[i].bytes.pss,snap.top[i].has_rss?"rss":"pss_fallback",
        (unsigned long long)snap.top[i].begin,(unsigned long long)snap.top[i].end,snap.top[i].name);
    for(unsigned i=0;i<count&&top[i].size;++i)fprintf(stderr,"FP_MEM_HLE request=%u sample=%u size_kib=%llu address=%llx guest_return=%llx\n",
        request,sample,(unsigned long long)(top[i].size>>10),(unsigned long long)top[i].address,(unsigned long long)top[i].caller);
    fflush(stderr);
}
static unsigned fp_mem_request(void) {
    char text[PROP_VALUE_MAX]={0};__system_property_get("debug.fp.mem_capture",text);
    if(text[0]<'1'||text[0]>'9')return 0;
    char* end;unsigned long n=strtoul(text,&end,10);return *end||n>UINT32_MAX?0:(unsigned)n;
}
static void* fp_mem_capture_worker(void* unused) {
    fp_native_worker("memory-capture", 1);
    (void)unused;pthread_setname_np(pthread_self(),"fp-mem-capture");setpriority(PRIO_PROCESS,gettid(),10);unsigned last=0;
    for(;;){unsigned request=fp_mem_request();
        if(request&&request!=last){
            last=request;struct timespec now;clock_gettime(CLOCK_MONOTONIC,&now);char directory[1024];
            const char* bases[]={FP_MEM_CAPTURE_PUBLIC_ROOT,getenv("FROSTPUNK_FILES_DIR")};int made=0;
            for(unsigned i=0;i<2;++i)if(bases[i]&&*bases[i]){
                int n=snprintf(directory,sizeof(directory),"%s/q33-mem-%d-%u-%llu",bases[i],getpid(),request,(unsigned long long)((uint64_t)now.tv_sec*1000000000u+now.tv_nsec));
                if(n>0&&n<(int)sizeof(directory)&&mkdir(directory,0700)==0){made=1;break;}}
            if(made){fprintf(stderr,"FP_MEM_CAPTURE_DIR request=%u path=%s\n",request,directory);fflush(stderr);
                for(unsigned sample=0;sample<16&&fp_mem_request()==request;++sample){
                    fp_mem_capture_sample(directory,request,sample);struct timespec delay={0,500000000};nanosleep(&delay,NULL);}}
            else{fprintf(stderr,"FP_MEM_CAPTURE_ERROR request=%u mkdir_errno=%d\n",request,errno);fflush(stderr);}
        }
        struct timespec delay={0,250000000};nanosleep(&delay,NULL);
    }
    return NULL;
}
static void fp_mem_capture_configure(void) {
    char value[PROP_VALUE_MAX]={0};__system_property_get("debug.fp.mem_capture",value);
    if(!*value||!strcmp(value,"0"))return;
    atomic_store_explicit(&fp_heap_capture_enabled,1,memory_order_relaxed);
    pthread_attr_t attr;pthread_t thread;int error=pthread_attr_init(&attr);
    if(error){fprintf(stderr,"FP_MEM_CAPTURE_ERROR attr=%d\n",error);return;}
    error=pthread_attr_setstacksize(&attr,128u*1024);
    if(!error)error=pthread_create(&thread,&attr,fp_mem_capture_worker,NULL);pthread_attr_destroy(&attr);
    if(!error)pthread_detach(thread);else fprintf(stderr,"FP_MEM_CAPTURE_ERROR pthread=%d\n",error);
}
static void fp_memory_capture_start(void) {int saved=errno;static pthread_once_t once=PTHREAD_ONCE_INIT;pthread_once(&once,fp_mem_capture_configure);errno=saved;}
#else
static void fp_memory_capture_start(void){}
static void fp_heap_record_change(uint64_t address,uint64_t size,int add){(void)address;(void)size;(void)add;}
static uint64_t fp_heap_caller_enter(const void* c){(void)c;return UINT64_MAX;}
static void fp_heap_caller_leave(uint64_t previous){(void)previous;}
#endif
