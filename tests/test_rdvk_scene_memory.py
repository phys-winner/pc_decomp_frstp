"""Compile actual ring/scene trim methods with Vulkan/libc mocks; no device required."""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/relay-1129b/w2a-tests'
OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(ROOT / 'tools'))
from leaf_probe import windows_toolchain


def body(source, name):
    start = source.index(name)
    pos = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[pos] == '{') - (source[pos] == '}')
        pos += 1
    return source[start:pos]


def test_scene_memory():
    header = (ROOT / 'android/vulkan/lib/device.h').read_text()
    source = (ROOT / 'android/vulkan/lib/device.cpp').read_text()
    allocation = header[header.index('enum class MemoryKind'):header.index('/* Sub-allocates')]
    ring = header[header.index('struct Slice {'):header.index('enum : uint32_t {')]
    methods = source[source.index('void Ring::init'):source.index('/* ------------------------------------------------------------------ device */')]
    pre = r'''
    #include <algorithm>
    #include <atomic>
    #include <cassert>
    #include <cstdint>
    #include <cstdio>
    #include <cstdarg>
    #include <deque>
    #include <mutex>
    #include <string>
    #include <vector>
    #include <unordered_map>
    #include <vulkan/vulkan.h>
    namespace rdvk {
    #define M_PURGE_ALL -104
    #define M_PURGE -101
    static bool ring_off=false,heap_off=false,unavailable=false;
    static bool bionic=false,reject_all=false,reject_purge=false;
    static unsigned heap_calls=0,lookup_calls=0,mallopt_calls=0;
    static std::vector<int> purge_options;
    static std::string last_log;
    static std::string property(const char* name) {
        if(std::string(name)=="debug.fp.rdvk_scene_ring_trim")return ring_off?"0":"";
        if(std::string(name)=="debug.fp.rdvk_scene_heap_trim")return heap_off?"0":"";
        return "1";
    }
    static int mock_trim(size_t n){assert(n==0);++heap_calls;return 1;}
    #define RTLD_DEFAULT nullptr
    static int mock_mallopt(int option,int value){
        assert(value==0);assert(option==M_PURGE_ALL||option==M_PURGE);
        ++mallopt_calls;purge_options.push_back(option);
        return option==M_PURGE_ALL?!reject_all:!reject_purge;
    }
    static void* dlsym(void*,const char* name){++lookup_calls;
        if(std::string(name)=="malloc_trim")return unavailable||bionic?nullptr:reinterpret_cast<void*>(&mock_trim);
        assert(std::string(name)=="mallopt");
        return unavailable?nullptr:reinterpret_cast<void*>(&mock_mallopt);
    }
    static uint64_t mono_ns(){static uint64_t n=0;return n+=1000;}
    static void log(const char* format,...) {
        char line[1024];va_list args;va_start(args,format);vsnprintf(line,sizeof(line),format,args);va_end(args);
        last_log=line;
    }
    static void vk_check(VkResult r,const char*) { assert(r==VK_SUCCESS); }
    '''
    mock = r'''
    struct MockMemory {
        unsigned live=0,next=0;uint8_t storage[1024]{};
        Allocation allocate(const VkMemoryRequirements& r,VkMemoryPropertyFlags,unsigned,bool,MemoryKind k) {
            Allocation a;a.memory=(VkDeviceMemory)(uintptr_t)(++next);a.size=r.size;
            a.mapped=storage;a.kind=k;++live;return a;
        }
        void release(const Allocation& a) { if(a.memory){assert(live);--live;} }
    };
    struct Gpu { VkDevice device={}; MockMemory memory; Ring staging,stream;
        std::atomic<uint64_t> upload_ring_{0};uint64_t garbage_bytes=0;
        uint64_t completed(){return 100;}
        uint64_t pending_garbage() const { return garbage_bytes; }
        void trim_scene_memory();
    } gpu;
    std::unordered_map<VkBuffer,VkDeviceSize> buffers;
    VkResult mock_create(VkDevice,const VkBufferCreateInfo* i,const VkAllocationCallbacks*,VkBuffer* b) {
        static uintptr_t next=0;*b=(VkBuffer)(++next);buffers[*b]=i->size;return VK_SUCCESS;
    }
    void mock_requirements(VkDevice,VkBuffer b,VkMemoryRequirements* r) { r->size=buffers.at(b);r->alignment=16;r->memoryTypeBits=1; }
    void mock_destroy(VkDevice,VkBuffer b,const VkAllocationCallbacks*) { if(b)assert(buffers.erase(b)==1); }
    VkResult mock_bind(VkDevice,VkBuffer,VkDeviceMemory,VkDeviceSize) { return VK_SUCCESS; }
    struct { decltype(&mock_create) vkCreateBuffer=mock_create;decltype(&mock_requirements) vkGetBufferMemoryRequirements=mock_requirements;
             decltype(&mock_destroy) vkDestroyBuffer=mock_destroy;decltype(&mock_bind) vkBindBufferMemory=mock_bind; } vk;
    '''
    test = r'''
    }
    int main(int argc,char** argv) {
        using namespace rdvk;
        std::string mode=argc>1?argv[1]:"default";
        ring_off=mode=="rings-off"||mode=="both-off";
        heap_off=mode=="heap-off"||mode=="both-off";
        unavailable=mode=="unavailable";
        bionic=mode=="bionic"||mode=="bionic-fallback"||mode=="bionic-reject";
        reject_all=mode=="bionic-fallback"||mode=="bionic-reject";
        reject_purge=mode=="bionic-reject";
        Ring ring;ring.init(VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,32,16);
        auto a=ring.allocate(32);ring.retain(a.chunk);ring.frame_end(1);
        ring.allocate(32);ring.frame_end(2);
        ring.allocate(32);ring.frame_end(3);
        assert(ring.trim_completed(2)==32); // idle completed b only: a pinned, c future
        assert(ring.bytes()==64&&ring.stats().pinned==1);
        assert(ring.trim_completed(2)==0); // idempotent; no duplicate free-slot insertion
        ring.release(a.chunk,4);
        assert(ring.trim_completed(3)==32); // completed active c; bumped retired a survives
        assert(ring.bytes()==32);
        assert(ring.trim_completed(4)==32&&ring.bytes()==0);
        auto d=ring.allocate(32);assert(d.buffer); // cleared slot reused safely
        assert(ring.trim_completed(100)==0); // UINT64_MAX: commands have not been submitted
        ring.frame_end(5);ring.retain(d.chunk);
        assert(ring.trim_completed(5)==0); // active DISCARD contents remain pinned
        ring.release(d.chunk,6);assert(ring.trim_completed(5)==0);
        assert(ring.trim_completed(6)==32);ring.destroy();
        assert(gpu.memory.live==0&&buffers.empty());

        gpu.stream.init(VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,32,16);
        gpu.staging.init(VK_BUFFER_USAGE_TRANSFER_SRC_BIT,32,16);
        auto pinned=gpu.stream.allocate(32);gpu.stream.retain(pinned.chunk);gpu.stream.frame_end(10);
        gpu.staging.allocate(32);gpu.staging.frame_end(10);
        gpu.trim_scene_memory();
        assert(gpu.stream.bytes()==32); // no loss of city Buffer contents
        assert(gpu.staging.bytes()==(ring_off?32:0));
        assert(gpu.upload_ring_.load()==(ring_off?0:gpu.staging.bytes()));
        assert(heap_calls==(!heap_off&&!unavailable&&!bionic?1u:0u));
        assert(lookup_calls==(!heap_off?(unavailable||bionic?2u:1u):0u));
        assert(mallopt_calls==(bionic?(reject_all?2u:1u):0u));
        if(bionic) {
            assert(purge_options[0]==M_PURGE_ALL);
            if(reject_all)assert(purge_options[1]==M_PURGE);
            assert(last_log.find(reject_all?"heap_method=mallopt(M_PURGE)":"heap_method=mallopt(M_PURGE_ALL)")!=std::string::npos);
            assert(last_log.find(reject_purge?"heap_result=0":"heap_result=1")!=std::string::npos);
        } else assert(last_log.find(!heap_off&&!unavailable?"heap_method=malloc_trim":"heap_method=none")!=std::string::npos);
        gpu.stream.release(pinned.chunk,11);
        gpu.trim_scene_memory();
        assert(gpu.stream.bytes()==(ring_off?32:0));
        assert(heap_calls==(!heap_off&&!unavailable&&!bionic?2u:0u));
        assert(lookup_calls==(!heap_off?(unavailable||bionic?2u:1u):0u)); // cached symbol, including unavailable case
        assert(mallopt_calls==(bionic?(reject_all?4u:2u):0u));
        gpu.stream.destroy();gpu.staging.destroy();assert(gpu.memory.live==0&&buffers.empty());
        assert(last_log.find("garbage_kb=") != std::string::npos);
        puts("PASS: actual scene/ring methods; completion, pinning, serial bump, slot reuse, unsubmitted data, switches, libc availability");
    }
    '''
    fixture = OUT / 'scene_memory_fixture.cpp'
    fixture.write_text(pre + allocation + ring + mock + methods + '\n'
                       + body(source, 'void Gpu::trim_scene_memory(') + test)
    tool_bin, env = windows_toolchain()
    exe = OUT / 'scene_memory_fixture.exe'
    cmd = [str(tool_bin / 'cl.exe'), '/nologo', '/EHsc', '/std:c++17', '/W4',
           '/I' + str(ROOT / 'build/dxvk-source/include/vulkan/include'), str(fixture),
           '/Fo' + str(OUT / 'scene_memory_fixture.obj'), '/Fe' + str(exe)]
    result = subprocess.run(cmd, cwd=OUT, env=env, capture_output=True, text=True)
    log = subprocess.list2cmdline(cmd) + '\n' + result.stdout + result.stderr
    if not result.returncode:
        for mode in ['default', 'rings-off', 'heap-off', 'both-off', 'unavailable', 'bionic', 'bionic-fallback', 'bionic-reject']:
            result = subprocess.run([str(exe), mode], capture_output=True, text=True)
            log += f'\n{mode}: exit={result.returncode}\n' + result.stdout + result.stderr
            if result.returncode:
                break
    (OUT / 'results.txt').write_text(log)
    print(log)
    assert result.returncode == 0, log


def test_deferred_garbage():
    """Homes deferred onto a slot other than the one begin_frame recycles still drop once
    their submission serial has completed. The recording serial stays. No pressure limit."""
    source = (ROOT / 'android/vulkan/lib/device.cpp').read_text()
    pre = r'''
    #include <atomic>
    #include <cstdint>
    #include <functional>
    #include <mutex>
    #include <utility>
    #include <vector>
    namespace rdvk {
    struct Frame {
        struct Garbage { std::function<void()> destroy; uint64_t bytes, serial; };
        std::vector<Garbage> garbage;
        uint64_t serial = 0;
    };
    '''
    methods = (
        body(source, 'void Gpu::defer(')
        + body(source, 'void Gpu::retire_garbage(')
        + body(source, 'void Gpu::collect_garbage(')
    )
    test = r'''
    struct Gpu {
        static constexpr unsigned FRAMES = 3;
        Frame frames_[FRAMES];
        std::mutex garbage_mutex_;
        std::atomic<uint64_t> serial_{9};
        std::atomic<uint64_t> completed_{6};
        std::atomic<uint64_t> garbage_bytes_{0}, garbage_count_{0};
        unsigned frame_slots() const { return FRAMES; }
        uint64_t completed() const { return completed_.load(); }
        uint64_t pending_garbage() const { return garbage_bytes_.load(); }
        void defer(std::function<void()> destroy, uint64_t bytes = 0);
        void retire_garbage(Frame& frame, uint64_t done);
        void collect_garbage();
    };
    '''
    main = r'''
    #include <cassert>
    #include <cstdio>
    int freed = 0;
    int main() {
        rdvk::Gpu gpu;
        gpu.defer([&]{ ++freed; }, 40ull << 20);          /* serial 9, slot 0: still recording */
        gpu.serial_.store(6);
        gpu.defer([&]{ ++freed; }, 40ull << 20);          /* serial 6, slot 0: completed */
        gpu.serial_.store(7);
        gpu.defer([&]{ ++freed; }, 40ull << 20);          /* serial 7, slot 1: not completed */
        gpu.serial_.store(9);
        assert(gpu.pending_garbage() == (120ull << 20));
        assert(gpu.garbage_count_.load() == 3);
        gpu.collect_garbage();                            /* limit is not consulted */
        assert(freed == 1);
        assert(gpu.pending_garbage() == (80ull << 20));
        assert(gpu.garbage_count_.load() == 2);
        gpu.completed_.store(7);
        gpu.collect_garbage();
        assert(freed == 2);
        assert(gpu.pending_garbage() == (40ull << 20));  /* recording serial 9 stays */
        gpu.completed_.store(9);
        gpu.collect_garbage();
        assert(freed == 2);                               /* serial == recording is in flight */
        gpu.serial_.store(10);
        gpu.collect_garbage();
        assert(freed == 3);
        assert(gpu.pending_garbage() == 0 && gpu.garbage_count_.load() == 0);
        puts("PASS: deferred homes retire on completed serial across slots, recording serial kept");
    }
    '''
    fixture = OUT / 'deferred_garbage_fixture.cpp'
    fixture.write_text(pre + test + methods + '\n}\n' + main)
    tool_bin, env = windows_toolchain()
    exe = OUT / 'deferred_garbage_fixture.exe'
    cmd = [str(tool_bin / 'cl.exe'), '/nologo', '/EHsc', '/std:c++17', '/W4',
           str(fixture), '/Fo' + str(OUT / 'deferred_garbage_fixture.obj'), '/Fe' + str(exe)]
    result = subprocess.run(cmd, cwd=OUT, env=env, capture_output=True, text=True)
    log = subprocess.list2cmdline(cmd) + '\n' + result.stdout + result.stderr
    if not result.returncode:
        result = subprocess.run([str(exe)], capture_output=True, text=True)
        log += f'\nexit={result.returncode}\n' + result.stdout + result.stderr
    (OUT / 'deferred-results.txt').write_text(log)
    print(log)
    assert result.returncode == 0, log


if __name__ == '__main__':
    test_scene_memory()
    test_deferred_garbage()
