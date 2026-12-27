#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include "objects.h"
#include "context.h"
#include "../ui_texture_shrink.h"
namespace rdvk {
Gpu::~Gpu() {}
Gpu gpu;
Context g_ctx;
Vk vk;
static bool off=false;
static unsigned allocations=0,uploads=0,views=0;
static std::unordered_map<VkImage,std::vector<uint32_t>> contents;
static std::string property(const char* name) { assert(std::string(name)=="debug.fp.rdvk_font_lazy");return off?"0":""; }
void log(const char*,...) {}
[[noreturn]] void stop(const char*,...) { abort(); }
bool memory_stats_enabled(){return false;}
std::atomic<uint64_t> g_layout_epoch{0};
std::atomic<uint64_t> font_log_frame{0};
bool first_time(const char*){return false;}
void log_image_memory(){}
struct ImageKey {};
static ImageKey image_key(Texture*,bool){return {};}
static void image_memory_change(ImageKey,uint64_t,bool){}
void check_image_format(VkFormat,VkImageUsageFlags){}
void data_format_use(VkFormat,uint32_t,uint32_t,uint32_t,uint32_t){}
const char* vk_result(VkResult){return "mock";}
void vk_check(VkResult r,const char*){assert(r==VK_SUCCESS);}
void Context::memory_checkpoint(bool){}
void Context::upload_texture_initial(Texture* t,const d3d::SUBRESOURCE_DATA* data){
    assert(t->image);++uploads;
    auto& pixels=contents[t->image];pixels.resize(size_t(t->width)*t->height);
    for(unsigned y=0;y<t->height;++y)memcpy(pixels.data()+size_t(y)*t->width,
        reinterpret_cast<const uint8_t*>(data->pSysMem)+size_t(y)*data->SysMemPitch,size_t(t->width)*4);
    std::fill(t->layouts.begin(),t->layouts.end(),VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}
Allocation Allocator::allocate(const VkMemoryRequirements& r,VkMemoryPropertyFlags,VkMemoryPropertyFlags,bool,MemoryKind k){
    Allocation a;a.size=r.size;a.memory=(VkDeviceMemory)(uintptr_t)(++allocations);a.kind=k;return a;
}
void Allocator::log_usage(const char*,uint64_t){}
Object::Object(Kind k):vtable(0),kind(k){}
void add_ref(Object* o){++o->refs;}
static Format bgra{VK_FORMAT_B8G8R8A8_UNORM,VK_FORMAT_B8G8R8A8_UNORM,VK_IMAGE_ASPECT_COLOR_BIT,1,4};
const Format& format(uint32_t){return bgra;}
uint32_t view_format_list(uint32_t,VkFormat,VkFormat[8]){return 0;}
VkFormat view_format(uint32_t,VkImageAspectFlags* a){if(a)*a=VK_IMAGE_ASPECT_COLOR_BIT;return bgra.view;}
static VkResult mock_create(VkDevice,const VkImageCreateInfo* i,const VkAllocationCallbacks*,VkImage* image){
    assert(i->extent.width==2048&&i->extent.height==2048&&i->mipLevels==1&&i->arrayLayers==1);
    static uintptr_t n=0;*image=(VkImage)++n;return VK_SUCCESS;
}
static void mock_require(VkDevice,VkImage,VkMemoryRequirements* r){r->size=2048*2048*4;r->alignment=4096;r->memoryTypeBits=1;}
static VkResult mock_bind(VkDevice,VkImage,VkDeviceMemory,VkDeviceSize){return VK_SUCCESS;}
static VkResult mock_view(VkDevice,const VkImageViewCreateInfo* i,const VkAllocationCallbacks*,VkImageView* v){
    assert(i->image);*v=(VkImageView)(uintptr_t)(++views);return VK_SUCCESS;
}
thread_local uint64_t font_creation_owner=0;
thread_local uint32_t font_creation_page=0;
uint32_t allocate_texture_image(Texture*,VkFormat);




namespace geometry { void written(const Buffer*) {} }
struct Barriers { std::vector<VkImageMemoryBarrier> images; VkPipelineStageFlags src=0,dst=0;
    void flush(VkCommandBuffer) { for(auto b:images)assert(b.image);images.clear(); } } barriers;
static void layout_access(VkImageLayout,bool,VkPipelineStageFlags& stage,VkAccessFlags& access){stage=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;access=0;}
static bool writable_attachment_layout(VkImageLayout){return false;}
void Context::lean_materialize(Texture*){}
void Context::end_pass(uint8_t){}
void Context::wait_for(Resource*){}
uint8_t* Context::discard(Buffer*,uint32_t){return nullptr;}
void Context::upload_buffer(Buffer*,uint32_t,const void*,uint32_t,bool){abort();}
bool Gpu::recording_thread(bool){return true;}
void Gpu::upload_reserve(uint64_t){}
void Gpu::upload(std::function<void(VkCommandBuffer)> fn,uint64_t){fn(VK_NULL_HANDLE);}
static std::vector<uint8_t> ring_bytes;
Slice Ring::allocate(VkDeviceSize n,VkDeviceSize){ring_bytes.resize(size_t(n));return {(VkBuffer)1,0,n,ring_bytes.data(),-1};}
void Ring::release(int32_t,uint64_t){}
static void mock_barrier(VkCommandBuffer,VkPipelineStageFlags,VkPipelineStageFlags,VkDependencyFlags,uint32_t,const VkMemoryBarrier*,uint32_t,const VkBufferMemoryBarrier*,uint32_t,const VkImageMemoryBarrier*){}
static void mock_upload(VkCommandBuffer,VkBuffer,VkImage image,VkImageLayout,uint32_t n,const VkBufferImageCopy* copy){
    assert(image);auto& p=contents[image];p.resize(2048*2048);
    for(unsigned i=0;i<n;++i)for(unsigned y=0;y<copy[i].imageExtent.height;++y)
        memcpy(p.data()+size_t(copy[i].imageOffset.y+y)*2048+copy[i].imageOffset.x,
            ring_bytes.data()+copy[i].bufferOffset+size_t(y)*copy[i].imageExtent.width*4,copy[i].imageExtent.width*4);
}
static void mock_copy(VkCommandBuffer,VkImage source,VkImageLayout,VkImage destination,VkImageLayout,uint32_t n,const VkImageCopy* copies){
    assert(source&&destination);auto& d=contents[destination];auto& s=contents.at(source);d.resize(2048*2048);
    for(unsigned i=0;i<n;++i)for(unsigned y=0;y<copies[i].extent.height;++y)
        memcpy(d.data()+size_t(copies[i].dstOffset.y+y)*2048+copies[i].dstOffset.x,
            s.data()+size_t(copies[i].srcOffset.y+y)*2048+copies[i].srcOffset.x,copies[i].extent.width*4);
}
static uint8_t* readback_pixels=nullptr;
static void mock_readback(VkCommandBuffer,VkImage image,VkImageLayout,VkBuffer,uint32_t n,const VkBufferImageCopy* copies){
    assert(image&&readback_pixels);for(unsigned i=0;i<n;++i){const auto& c=copies[i];
        unsigned pitch=(c.bufferRowLength?c.bufferRowLength:c.imageExtent.width)*4;
        for(unsigned y=0;y<c.imageExtent.height;++y)memcpy(readback_pixels+c.bufferOffset+size_t(y)*pitch,
            contents.at(image).data()+size_t(c.imageOffset.y+y)*2048+c.imageOffset.x,c.imageExtent.width*4);
    }
}
constexpr uint64_t D_DESCRIPTORS=1;
unsigned Gpu::frame_slots() const {return 3;}
