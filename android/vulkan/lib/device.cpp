#include "../../host/native_worker.h"
#include "formats.h"
#include "pipeline.h"
#include "stability.h"
#include "device.h"
#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <pthread.h>
#include <system_error>
#include "rdvk.h"
#include "shaderlib_device.h"
#include "compat_render.h"
#include "compat_needs.h"
#include "../texture_memory_defaults.h"
#include "../load_memory_policy.h"
#include <cstdio>
#include <dlfcn.h>
#include <malloc.h>

namespace rdvk {
Vk vk;
Gpu gpu;
namespace { uint64_t mono_ns(); }

/* Failure path: fixed storage and atomic counters, no renderer/allocator/queue locks.
 * Fence status is a best-effort Vulkan query, not an async-signal-safe operation. */
size_t Gpu::failure_context(char* out, size_t cap) const {
    size_t pos = size_t(snprintf(out, cap,
        "RDVK_LOST_CONTEXT tessellation_enabled=%u pipeline_cache_bytes=%llu last_submit=%llu last_submit_attempt=%llu last_completed=%llu memory_MB=%llu query_pools=%llu\n",
        unsigned(caps.tessellation), (unsigned long long)renderer_cache_bytes.load(std::memory_order_relaxed),
        (unsigned long long)submitted_.load(std::memory_order_relaxed),
        (unsigned long long)renderer_submit_attempt.load(std::memory_order_relaxed),
        (unsigned long long)completed_.load(std::memory_order_relaxed),
        (unsigned long long)(memory.allocated_bytes() >> 20),
        (unsigned long long)renderer_query_pools.load(std::memory_order_relaxed)));
    for (unsigned i = 0; i < FRAMES && pos < cap; ++i) {
        if (!device || !frames_[i].fence || !vk.vkGetFenceStatus) continue;
        int status = int(vk.vkGetFenceStatus(device, frames_[i].fence));
        pos += size_t(snprintf(out + pos, cap - pos,
            "RDVK_LOST_CONTEXT fence_slot=%u status=%d\n", i, status));
    }
    return std::min(pos, cap - 1);
}

Gpu::~Gpu() { stop_submit_thread(); }

const char* vk_result(VkResult r) {
    switch (r) {
    case VK_SUCCESS: return "SUCCESS"; case VK_NOT_READY: return "NOT_READY"; case VK_TIMEOUT: return "TIMEOUT";
    case VK_SUBOPTIMAL_KHR: return "SUBOPTIMAL"; case VK_ERROR_OUT_OF_HOST_MEMORY: return "OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "OUT_OF_DEVICE_MEMORY"; case VK_ERROR_DEVICE_LOST: return "DEVICE_LOST";
    case VK_ERROR_OUT_OF_DATE_KHR: return "OUT_OF_DATE"; case VK_ERROR_SURFACE_LOST_KHR: return "SURFACE_LOST";
    case VK_ERROR_INITIALIZATION_FAILED: return "INITIALIZATION_FAILED"; case VK_ERROR_FEATURE_NOT_PRESENT: return "FEATURE_NOT_PRESENT";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "EXTENSION_NOT_PRESENT"; default: return "OTHER";
    }
}
void vk_check(VkResult r, const char* what) {
    if (r == VK_SUCCESS) return;
    /* The renderer failure policy: a lost device at any time, any other Vulkan failure before the first presented
       frame (the renderer did not start) is recorded for the launcher; later ones stay ordinary crashes. */
    if (r == VK_ERROR_DEVICE_LOST) renderer_stop(true, "%s: VK_ERROR_DEVICE_LOST (%d)", what, int(r));
    if (!renderer_has_presented()) renderer_stop(false, "%s failed: %d %s", what, int(r), vk_result(r));
    stop("%s failed: %d %s", what, int(r), vk_result(r));
}

/* ------------------------------------------------------------------ allocator */
void Allocator::init(const VkPhysicalDeviceMemoryProperties& properties, VkDeviceSize granularity) {
    properties_ = properties;
    granularity_ = std::max<VkDeviceSize>(granularity, 1);
}
int Allocator::choose(uint32_t bits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred, VkMemoryPropertyFlags avoid) const {
    if (avoid) {
        int t = choose(bits & ~[&] { uint32_t m = 0; for (uint32_t i = 0; i < properties_.memoryTypeCount; ++i)
                                         if (properties_.memoryTypes[i].propertyFlags & avoid) m |= 1u << i; return m; }(),
                       required, preferred & ~avoid);
        if (t >= 0) return t;
    }
    int fallback = -1;
    for (uint32_t i = 0; i < properties_.memoryTypeCount; ++i) {
        if (!(bits & (1u << i))) continue;
        VkMemoryPropertyFlags f = properties_.memoryTypes[i].propertyFlags;
        if ((f & required) != required) continue;
        if ((f & preferred) == preferred) return int(i);
        if (fallback < 0) fallback = int(i);
    }
    return fallback;
}
Allocation Allocator::allocate(const VkMemoryRequirements& req, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred, bool dedicated, MemoryKind kind) {
    bool staging_kind = kind == MemoryKind::StagingBuffer || kind == MemoryKind::StagingTexture;
    int type = choose(req.memoryTypeBits, required, preferred | required, staging_kind ? staging_avoid_ : 0);
    if (type < 0) stop("no memory type for bits=0x%x required=0x%x", req.memoryTypeBits, required);
    bool host = properties_.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    constexpr VkDeviceSize BLOCK = 64ull << 20;
    Allocation out;
    out.type = uint32_t(type);
    out.kind = kind;
    if (dedicated || req.size >= BLOCK / 2) {
        VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        info.allocationSize = req.size;
        info.memoryTypeIndex = uint32_t(type);
        vk_check(vk.vkAllocateMemory(gpu.device, &info, nullptr, &out.memory), "vkAllocateMemory(dedicated)");
        out.size = req.size;
        if (host) { void* p = nullptr; vk_check(vk.vkMapMemory(gpu.device, out.memory, 0, VK_WHOLE_SIZE, 0, &p), "vkMapMemory"); out.mapped = static_cast<uint8_t*>(p); }
        allocated_ += req.size; used_ += req.size;
        account(out);
        return out;
    }
    VkDeviceSize alignment = std::max(req.alignment, granularity_);
    std::lock_guard lock(mutex_);
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t b = 0; b < blocks_.size(); ++b) {
            Block& block = blocks_[b];
            if (block.type != uint32_t(type) || !block.memory) continue;
            for (size_t r = 0; r < block.free.size(); ++r) {
                Range range = block.free[r];
                VkDeviceSize start = (range.offset + alignment - 1) / alignment * alignment;
                if (start + req.size > range.offset + range.size) continue;
                VkDeviceSize end = start + req.size;
                block.free.erase(block.free.begin() + long(r));
                if (end < range.offset + range.size) block.free.insert(block.free.begin() + long(r), Range{end, range.offset + range.size - end});
                if (start > range.offset) block.free.insert(block.free.begin() + long(r), Range{range.offset, start - range.offset});
                out.memory = block.memory; out.offset = start; out.size = req.size; out.block = int32_t(b);
                out.mapped = block.mapped ? block.mapped + start : nullptr;
                used_ += req.size;
                account(out);
                return out;
            }
        }
        Block block;
        VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        info.allocationSize = BLOCK;
        info.memoryTypeIndex = uint32_t(type);
        vk_check(vk.vkAllocateMemory(gpu.device, &info, nullptr, &block.memory), "vkAllocateMemory(block)");
        if (host) { void* p = nullptr; vk_check(vk.vkMapMemory(gpu.device, block.memory, 0, VK_WHOLE_SIZE, 0, &p), "vkMapMemory"); block.mapped = static_cast<uint8_t*>(p); }
        block.size = BLOCK; block.type = uint32_t(type); block.free.push_back(Range{0, BLOCK});
        allocated_ += BLOCK;
        auto empty = std::find_if(blocks_.begin(), blocks_.end(), [](const Block& b) { return !b.memory; });
        if (empty != blocks_.end()) *empty = std::move(block); else blocks_.push_back(std::move(block));
    }
    stop("allocator: no space for %llu bytes", (unsigned long long)req.size);
}
void Allocator::release(const Allocation& a) {
    if (!a.memory) return;
    categories_[unsigned(a.kind)].fetch_sub(a.size, std::memory_order_relaxed);
    if (properties_.memoryTypes[a.type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) host_visible_ -= a.size;
    if (a.block < 0) {
        vk.vkFreeMemory(gpu.device, a.memory, nullptr);
        allocated_ -= a.size; used_ -= a.size;
        return;
    }
    std::lock_guard lock(mutex_);
    Block& block = blocks_.at(size_t(a.block));
    used_ -= a.size;
    auto it = std::lower_bound(block.free.begin(), block.free.end(), a.offset, [](const Range& r, VkDeviceSize o) { return r.offset < o; });
    it = block.free.insert(it, Range{a.offset, a.size});
    if (it + 1 != block.free.end() && it->offset + it->size == (it + 1)->offset) { it->size += (it + 1)->size; block.free.erase(it + 1); }
    if (it != block.free.begin() && (it - 1)->offset + (it - 1)->size == it->offset) { (it - 1)->size += it->size; block.free.erase(it); }
    /* Deferred resource destruction has already waited for GPU use. Return fully empty
     * blocks instead of retaining a scene's high-water mark on unified-memory phones.
     * Keep the slot stable: live allocations in other blocks carry its vector index. */
    if (block.free.size() == 1 && block.free[0].offset == 0 && block.free[0].size == block.size) {
        VkDeviceSize bytes = block.size;
        vk.vkFreeMemory(gpu.device, block.memory, nullptr);  /* also unmaps host-visible memory */
        block = Block{};
        allocated_ -= bytes;
        if (first_time("allocator_empty_block"))
            log("RDVK_MEMORY_TRIM released empty allocation block (%llu bytes); live resources unchanged", (unsigned long long)bytes);
    }
}
/* Includes resources awaiting deferred destruction: these are still physically resident.
 * Host visibility overlaps categories; it is not an additional CPU mirror. */
void Allocator::account(const Allocation& a) {
    categories_[unsigned(a.kind)].fetch_add(a.size, std::memory_order_relaxed);
    if (properties_.memoryTypes[a.type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) host_visible_ += a.size;
    log_usage("allocate", a.size);
}
bool memory_stats_enabled() {
    static const bool enabled = [] {
        std::string value = property("debug.fp.rdvk_memstats");
        return value == "1";
    }();
    return enabled;
}
bool release_driver_pools() {
    static const bool enabled=[] {
        std::string value=property("debug.fp.rdvk_pool_release");
        if(!value.empty())return value!="0";
        unsigned long long kib=0;char line[128];FILE* f=fopen("/proc/meminfo","re");
        if(f){while(fgets(line,sizeof(line),f))if(sscanf(line,"MemTotal: %llu",&kib)==1)break;fclose(f);}
        return fp_c3_small_ram(kib)!=0;
    }();
    return enabled;
}
static uint64_t load_ram_kib() {
    static const uint64_t kib=[] {unsigned long long n=0;char line[128];FILE* f=fopen("/proc/meminfo","re");
        if(f){while(fgets(line,sizeof(line),f))if(sscanf(line,"MemTotal: %llu",&n)==1)break;fclose(f);}return uint64_t(n);}();
    return kib;
}
static uint64_t load_setting(const char* name,uint64_t fallback,uint64_t maximum) {
    std::string s=property(name);if(s.empty())return fallback;
    if(s[0]<'0'||s[0]>'9')return fallback;
    char* end=nullptr;unsigned long long n=strtoull(s.c_str(),&end,10);
    return end==s.c_str()||*end ? fallback : std::min(uint64_t(n),maximum);
}
uint64_t load_upload_limit() {
    static uint64_t n=load_setting("debug.fp.rdvk_load_upload_mb",fp_c3_load_default_mb(load_ram_kib()),1024)<<20;return n;
}
uint64_t load_garbage_limit() {
    static uint64_t n=load_setting("debug.fp.rdvk_load_garbage_mb",fp_c3_load_default_mb(load_ram_kib()),1024)<<20;return n;
}
unsigned load_image_edge() {
    static unsigned n=[] {unsigned fallback=fp_c3_resident_world_edge(load_ram_kib());
        unsigned value=unsigned(load_setting("debug.fp.rdvk_image_edge",fallback,4096));return value&&value<64?fallback:value;}();return n;
}
unsigned load_batch_ops() {
    static unsigned n=unsigned(load_setting("debug.fp.rdvk_batch_ops",fp_c3_batch_ops(load_ram_kib()),65536));return n;
}
unsigned Gpu::frame_slots() const {
    static unsigned n=fp_c3_frame_slots(load_ram_kib(),unsigned(load_setting("debug.fp.rdvk_frames",UINT32_MAX,UINT32_MAX)));
    return n;
}
bool load_map_trim() {
    static bool enabled=load_setting("debug.fp.rdvk_map_trim",fp_c3_map_trim_default(load_ram_kib(),gpu.caps.driver_id==VK_DRIVER_ID_MESA_PANVK),1)!=0;
    return enabled;
}
#include "burst_memory_trace.h"
void Allocator::log_usage(const char* reason, uint64_t request) {
    if (!memory_stats_enabled()) return;
    uint64_t now = mono_ns(), old = log_time_.load(std::memory_order_relaxed);
    // Allocation-driven: still logs during the map load when no Present completes.
    if (request && now - old < 200000000ull && request < (32ull << 20)) return;
    if (request && !log_time_.compare_exchange_strong(old, now)) return;
    if (!request) log_time_.store(now, std::memory_order_relaxed);
    auto mb = [&](MemoryKind k) { return (unsigned long long)(categories_[unsigned(k)].load(std::memory_order_relaxed) >> 20); };
    log("RDVK_MEMORY reason=%s request_kb=%llu used_mb=%llu allocated_mb=%llu host_visible_mb=%llu "
        "raw_mb=%llu compressed_mb=%llu color_mb=%llu depth_mb=%llu cube_mb=%llu tex_staging_mb=%llu "
        "buffer_mb=%llu buf_staging_mb=%llu stream_mb=%llu upload_mb=%llu other_mb=%llu",
        reason, (unsigned long long)(request >> 10), (unsigned long long)(used_bytes() >> 20),
        (unsigned long long)(allocated_bytes() >> 20), (unsigned long long)(host_visible_.load() >> 20),
        mb(MemoryKind::RawTexture), mb(MemoryKind::CompressedTexture), mb(MemoryKind::ColorTarget), mb(MemoryKind::DepthTarget),
        mb(MemoryKind::CubeTarget), mb(MemoryKind::StagingTexture), mb(MemoryKind::Buffer), mb(MemoryKind::StagingBuffer),
        mb(MemoryKind::Stream), mb(MemoryKind::Upload), mb(MemoryKind::Other));
    gpu.log_load(reason);
}
void Allocator::destroy() {
    for (Block& b : blocks_) if (b.memory) vk.vkFreeMemory(gpu.device, b.memory, nullptr);
    blocks_.clear();
}

/* ------------------------------------------------------------------ ring */
void Ring::init(VkBufferUsageFlags usage, VkDeviceSize chunk, VkDeviceSize alignment) { usage_ = usage; chunk_ = chunk; alignment_ = alignment; }
int32_t Ring::make(VkDeviceSize size) {
    int32_t index;
    if (!empty_.empty()) { index = empty_.back(); empty_.pop_back(); }
    else { chunks_.emplace_back(); index = int32_t(chunks_.size() - 1); }
    Chunk& c = chunks_[size_t(index)];
    c.used = 0;
    c.settle_at = UINT64_MAX;
    c.refs.store(0, std::memory_order_relaxed);
    c.serial.store(0, std::memory_order_relaxed);
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size; info.usage = usage_; info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vk_check(vk.vkCreateBuffer(gpu.device, &info, nullptr, &c.buffer), "vkCreateBuffer(ring)");
    VkMemoryRequirements req; vk.vkGetBufferMemoryRequirements(gpu.device, c.buffer, &req);
    c.memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0, true, this == &gpu.staging ? MemoryKind::Upload : MemoryKind::Stream);
    vk_check(vk.vkBindBufferMemory(gpu.device, c.buffer, c.memory.memory, c.memory.offset), "vkBindBufferMemory(ring)");
    c.size = size;
    bytes_ += size;
    return index;
}
Slice Ring::allocate(VkDeviceSize size, VkDeviceSize alignment) {
    if (!alignment) alignment = alignment_;
    std::lock_guard lock(mutex_);
    if (active_ < 0 || (chunks_[size_t(active_)].used + alignment - 1) / alignment * alignment + size > chunks_[size_t(active_)].size) {
        if (active_ >= 0) retired_.push_back(active_);   /* serial set at frame_end */
        VkDeviceSize want = std::max(chunk_, (size + chunk_ - 1) / chunk_ * chunk_);
        /* Most recently idled first: chunks that stay idle age out and are freed (frame_done). */
        auto it = std::find_if(idle_.rbegin(), idle_.rend(), [&](int32_t i) { return chunks_[size_t(i)].size >= want; });
        if (it != idle_.rend()) { active_ = *it; idle_.erase(std::next(it).base()); }
        else active_ = make(want);
        chunks_[size_t(active_)].used = 0;
        chunks_[size_t(active_)].settle_at = UINT64_MAX;
    }
    Chunk& c = chunks_[size_t(active_)];
    c.settle_at = UINT64_MAX;
    c.serial.store(UINT64_MAX, std::memory_order_relaxed);   /* used by the commands being recorded */
    VkDeviceSize offset = (c.used + alignment - 1) / alignment * alignment;
    c.used = offset + size;
    return Slice{c.buffer, offset, size, c.memory.mapped + offset, active_};
}
void Ring::frame_end(uint64_t serial) {
    std::lock_guard lock(mutex_);
    for (int32_t i : retired_) if (chunks_[size_t(i)].serial == UINT64_MAX) chunks_[size_t(i)].serial = serial;
    /* The active chunk stays active across submissions until it is full; its serial is the last
     * submission that used it. */
    if (active_ >= 0 && chunks_[size_t(active_)].serial == UINT64_MAX) chunks_[size_t(active_)].serial = serial;
}
void Ring::frame_done(uint64_t completed) {
    std::lock_guard lock(mutex_);
    frame_released_ = 0;
    for (size_t i = 0; i < retired_.size();) {
        Chunk& c = chunks_[size_t(retired_[i])];
        /* refs first: a release bumps the serial before it drops its reference. */
        if (c.refs.load(std::memory_order_acquire) <= 0 && c.serial.load(std::memory_order_acquire) <= completed) {
            c.idle_since = completed;
            idle_.push_back(retired_[i]); retired_.erase(retired_.begin() + long(i));
        } else ++i;
    }
    /* Staging after the load: an active chunk with no queued upload bytes and a finished serial
     * is idle. Hold it for 8 completed submissions so per-frame uploads reuse it, then park it.
     * refs > 0 (dynamic contents) and serial > completed (in flight) stay. debug.fp.mem_trim=0
     * leaves this path off. debug.fp.rdvk_upload_trim still drops idle staging chunks below. */
    static const bool trim_uploads = property("debug.fp.rdvk_upload_trim") != "0";
    static const bool mem_trim = property("debug.fp.mem_trim") != "0";
    int32_t parked = -1;
    if (this == &gpu.staging && mem_trim && active_ >= 0) {
        Chunk& c = chunks_[size_t(active_)];
        if (noted_pending_.load(std::memory_order_relaxed) != 0) c.settle_at = UINT64_MAX;
        else {
            uint64_t serial = c.serial.load(std::memory_order_acquire);
            bool idle = c.refs.load(std::memory_order_acquire) <= 0 && serial != UINT64_MAX && serial <= completed;
            if (!idle) c.settle_at = UINT64_MAX;
            else {
                if (c.settle_at == UINT64_MAX) c.settle_at = completed;
                constexpr uint64_t kSettleFrames = 8;
                if (c.settle_at != completed && completed >= c.settle_at + kSettleFrames) {
                    c.idle_since = c.settle_at;
                    parked = active_;
                    idle_.push_back(active_);
                    active_ = -1;
                }
            }
        }
    }
    /* Chunks idle for 600 submissions go back to the allocator (load-time peaks, the chunks of
     * big DISCARDs); two stay for the next spike. */
    size_t keep = this == &gpu.staging && trim_uploads ? 0 : 2;
    for (size_t i = 0; i < idle_.size();) {
        Chunk& c = chunks_[size_t(idle_[i])];
        if (c.size > chunk_ || idle_[i] == parked || (idle_.size() > keep && ((this == &gpu.staging && trim_uploads) || completed > c.idle_since + 600))) {
            bool settled = idle_[i] == parked;
            if (settled) frame_released_ += c.size;
            vk.vkDestroyBuffer(gpu.device, c.buffer, nullptr);
            gpu.memory.release(c.memory);
            bytes_ -= c.size;
            c.buffer = VK_NULL_HANDLE; c.memory = Allocation{}; c.size = 0; c.used = 0;
            empty_.push_back(idle_[i]);
            idle_.erase(idle_.begin() + long(i));
            if (settled) {
                static bool logged = false;
                if (!logged) {
                    logged = true;
                    log("RDVK_SCENE_MEMORY reason=scene_settle upload_released_kb=%llu garbage_kb=%llu",
                        (unsigned long long)(frame_released_ >> 10),
                        (unsigned long long)(gpu.pending_garbage() >> 10));
                }
            }
        } else ++i;
    }
}
uint64_t Ring::trim_completed(uint64_t completed) {
    // Normal frame recycling keeps an active chunk and two stream spares. At a scene edge
    // those caches can go, but DISCARD contents retained by a Buffer must survive the trip.
    frame_done(completed);
    std::lock_guard lock(mutex_);
    uint64_t released = frame_released_;
    auto trim = [&](int32_t index) {
        Chunk& c = chunks_[size_t(index)];
        if (c.refs.load(std::memory_order_acquire) > 0 || c.serial.load(std::memory_order_acquire) > completed) return false;
        vk.vkDestroyBuffer(gpu.device, c.buffer, nullptr);
        gpu.memory.release(c.memory);
        released += c.size; bytes_ -= c.size;
        c.buffer = VK_NULL_HANDLE; c.memory = Allocation{}; c.size = 0; c.used = 0;
        empty_.push_back(index);
        return true;
    };
    for (size_t i = 0; i < idle_.size();) {
        if (trim(idle_[i])) idle_.erase(idle_.begin() + long(i)); else ++i;
    }
    if (active_ >= 0 && trim(active_)) active_ = -1;
    return released;
}
void Ring::release(int32_t chunk, uint64_t serial) {
    if (chunk < 0) return;
    Chunk& c = chunks_[size_t(chunk)];
    uint64_t current = c.serial.load(std::memory_order_relaxed);
    while (current < serial && !c.serial.compare_exchange_weak(current, serial, std::memory_order_release, std::memory_order_relaxed)) {}
    c.refs.fetch_sub(1, std::memory_order_release);
}
void Ring::pinned(uint64_t completed, std::vector<int32_t>& out) {
    std::lock_guard lock(mutex_);
    for (int32_t i : retired_) {
        const Chunk& c = chunks_[size_t(i)];
        if (c.refs.load(std::memory_order_acquire) > 0 && c.serial.load(std::memory_order_acquire) <= completed) out.push_back(i);
    }
}
void Ring::log_chunks() {
    std::lock_guard lock(mutex_);
    std::string text;
    char item[64];
    for (size_t i = 0; i < chunks_.size(); ++i) {
        const Chunk& c = chunks_[i];
        if (!c.size) continue;
        bool idle = std::find(idle_.begin(), idle_.end(), int32_t(i)) != idle_.end();
        snprintf(item, sizeof(item), " %zu:%lluMB/%s/r%d", i, (unsigned long long)(c.size >> 20),
                 int32_t(i) == active_ ? "active" : idle ? "idle" : "retired", c.refs.load(std::memory_order_relaxed));
        text += item;
    }
    log("RDVK_RING%s", text.c_str());
}
Ring::Stats Ring::stats() {
    std::lock_guard lock(mutex_);
    Stats s;
    s.chunks = uint32_t(chunks_.size() - empty_.size());
    s.idle = uint32_t(idle_.size());
    for (int32_t i : retired_) s.pinned += chunks_[size_t(i)].refs.load(std::memory_order_relaxed) > 0;
    return s;
}
void Ring::destroy() {
    for (Chunk& c : chunks_) { vk.vkDestroyBuffer(gpu.device, c.buffer, nullptr); gpu.memory.release(c.memory); }
    chunks_.clear();
}
void Ring::reset_uploads() {
    assert(this==&gpu.staging);
    std::lock_guard lock(mutex_);
    for(Chunk& c:chunks_){assert(c.refs.load()==0);if(c.buffer)vk.vkDestroyBuffer(gpu.device,c.buffer,nullptr);gpu.memory.release(c.memory);}
    chunks_.clear();retired_.clear();idle_.clear();empty_.clear();active_=-1;bytes_=0;
}

/* ------------------------------------------------------------------ device */
static bool has_extension(const std::vector<VkExtensionProperties>& list, const char* name) {
    return std::any_of(list.begin(), list.end(), [&](const VkExtensionProperties& e) { return !strcmp(e.extensionName, name); });
}

/* Diagnostic caps only reduce advertised capabilities; unset/invalid values are inert. */
static uint32_t capped_api(uint32_t reported, const std::string& value) {
    uint32_t cap = value == "11" ? VK_API_VERSION_1_1 : value == "12" ? VK_API_VERSION_1_2 : reported;
    return std::min(reported, cap);
}
static bool hidden_extension(const std::string& hidden, const char* name) {
    size_t start = 0;
    while (start < hidden.size()) {
        size_t end = hidden.find(',', start);
        if (end == std::string::npos) end = hidden.size();
        size_t first = hidden.find_first_not_of(" \t", start);
        size_t last = end;
        while (last > start && (hidden[last - 1] == ' ' || hidden[last - 1] == '\t')) --last;
        if (first != std::string::npos && first < last && hidden.compare(first, last - first, name) == 0) return true;
        start = end + 1;
    }
    return false;
}

bool Gpu::init() {
    FpNativeScope driver_workers("vulkan-driver");
    renderer_context_startup();
    const std::string loader_cap = property("debug.fp.rdvk_loader_cap");
    const std::string device_cap = property("debug.fp.rdvk_device_cap");
    const std::string hide_ext = property("debug.fp.rdvk_hide_ext");
    trace_submissions_ = property("debug.fp.rdvk_submit_wait") == "1";
    vk.vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(host->vk_get_instance_proc_addr());
    if (!vk.vkGetInstanceProcAddr) { log("RDVK_GPU no Vulkan provider"); return false; }
    auto enumerate_version = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(vk.vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
    uint32_t loader = VK_API_VERSION_1_0;
    if (enumerate_version && enumerate_version(&loader) != VK_SUCCESS) return false;
    const uint32_t reported_loader = loader;
    loader = capped_api(loader, loader_cap);
    log("RDVK_API loader_reported=%u.%u.%u loader_effective=%u.%u.%u",
        VK_API_VERSION_MAJOR(reported_loader), VK_API_VERSION_MINOR(reported_loader), VK_API_VERSION_PATCH(reported_loader),
        VK_API_VERSION_MAJOR(loader), VK_API_VERSION_MINOR(loader), VK_API_VERSION_PATCH(loader));
    if (loader < VK_API_VERSION_1_1) { log("RDVK_GPU needs a Vulkan 1.1 loader"); return false; }
    const char* force_compat = getenv("FROSTPUNK_RDVK_COMPAT");
    caps.compat = caps.compat || property("debug.fp.rdvk_compat") == "1" ||
        (force_compat && !strcmp(force_compat, "1")) || loader < VK_API_VERSION_1_3;
    vk.vkCreateInstance = reinterpret_cast<PFN_vkCreateInstance>(vk.vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkCreateInstance"));
    vk.vkEnumerateInstanceExtensionProperties = reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(
        vk.vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties"));
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Frostpunk";
    app.pEngineName = "Liquid Engine Vulkan (static recompilation port)";
    app.apiVersion = caps.compat ? VK_API_VERSION_1_1 : VK_API_VERSION_1_3;
    caps.requested_api = app.apiVersion;
    std::string burst_request=property("debug.fp.rdvk_burst_trace");
    burst_armed=burst_request=="arm"||burst_request=="1"||burst_request=="2";
    burst_trace_requested=burst_armed;
    const char* instance_extensions[] = {"VK_KHR_surface", "VK_KHR_android_surface",VK_EXT_DEBUG_UTILS_EXTENSION_NAME};
    burst_debug_utils=false;
    if(burst_armed){uint32_t n=0;vk.vkEnumerateInstanceExtensionProperties(nullptr,&n,nullptr);std::vector<VkExtensionProperties> ext(n);
        if(vk.vkEnumerateInstanceExtensionProperties(nullptr,&n,ext.data())==VK_SUCCESS)burst_debug_utils=has_extension(ext,VK_EXT_DEBUG_UTILS_EXTENSION_NAME);}
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = burst_debug_utils?3:2;
    info.ppEnabledExtensionNames = instance_extensions;
    VkResult r = vk.vkCreateInstance(&info, nullptr, &instance);
    if (r == VK_ERROR_INCOMPATIBLE_DRIVER && !caps.compat) {
        instance = VK_NULL_HANDLE; caps.compat = true;
        return init();
    }
    if (r != VK_SUCCESS) { log("RDVK_GPU vkCreateInstance %s", vk_result(r)); return false; }
#define RDVK_LOAD_I(name) vk.name = reinterpret_cast<PFN_##name>(vk.vkGetInstanceProcAddr(instance, #name));
    RDVK_VK_INSTANCE(RDVK_LOAD_I)
#undef RDVK_LOAD_I
    uint32_t count = 0;
    vk.vkEnumeratePhysicalDevices(instance, &count, nullptr);
    if (!count) { log("RDVK_GPU no physical device"); return false; }
    std::vector<VkPhysicalDevice> devices(count);
    vk.vkEnumeratePhysicalDevices(instance, &count, devices.data());
    physical = devices[0];

    std::vector<VkExtensionProperties> extensions;
    vk_check(vk.vkEnumerateDeviceExtensionProperties(physical, nullptr, &count, nullptr), "device extension count");
    extensions.resize(count);
    vk_check(vk.vkEnumerateDeviceExtensionProperties(physical, nullptr, &count, extensions.data()), "device extensions");
    extensions.resize(count);
    extensions.erase(std::remove_if(extensions.begin(), extensions.end(), [&](const VkExtensionProperties& ext) {
        if (!hidden_extension(hide_ext, ext.extensionName)) return false;
        log("RDVK_DEBUG hiding device extension %s", ext.extensionName);
        return true;
    }), extensions.end());

    VkPhysicalDevicePushDescriptorPropertiesKHR push{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PUSH_DESCRIPTOR_PROPERTIES_KHR};
    VkPhysicalDeviceDriverProperties driver{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    vk.vkGetPhysicalDeviceProperties(physical, &props.properties);
    caps.api = capped_api(props.properties.apiVersion, device_cap);
    if (caps.api < VK_API_VERSION_1_1) { log("RDVK_GPU needs a Vulkan 1.1 device"); return false; }
    /* Restart before querying promoted properties/features against an older physical device. */
    if (!caps.compat && caps.api < VK_API_VERSION_1_3) {
        vk.vkDestroyInstance(instance, nullptr); instance = VK_NULL_HANDLE;
        caps.compat = true;
        return init();
    }
    void** property_tail = &props.pNext;
    if (has_extension(extensions, "VK_KHR_push_descriptor")) { *property_tail = &push; property_tail = &push.pNext; }
    if (app.apiVersion >= VK_API_VERSION_1_2 || has_extension(extensions, "VK_KHR_driver_properties"))
        *property_tail = &driver;
    vk.vkGetPhysicalDeviceProperties2(physical, &props);
    const VkPhysicalDeviceLimits& limits = props.properties.limits;
    caps.vendor = props.properties.vendorID; caps.device_id = props.properties.deviceID;
    caps.driver_id = driver.driverID; caps.api = capped_api(props.properties.apiVersion, device_cap);
    log("RDVK_API device_reported=%u.%u.%u device_effective=%u.%u.%u requested=%u.%u",
        VK_API_VERSION_MAJOR(props.properties.apiVersion), VK_API_VERSION_MINOR(props.properties.apiVersion), VK_API_VERSION_PATCH(props.properties.apiVersion),
        VK_API_VERSION_MAJOR(caps.api), VK_API_VERSION_MINOR(caps.api), VK_API_VERSION_PATCH(caps.api),
        VK_API_VERSION_MAJOR(app.apiVersion), VK_API_VERSION_MINOR(app.apiVersion));
    if (caps.vendor == 0x5143 && caps.driver_id == VK_DRIVER_ID_QUALCOMM_PROPRIETARY && props.properties.driverVersion == 0x802fa029u) {
        const char* option = getenv("PORT_OPTION_FIX_QUALCOMM_SHADER_INTERFACE");
        caps.qualcomm_shader_interfaces = !option || strcmp(option, "0") != 0;
        log("RDVK_WORKAROUND name=qualcomm_shader_interfaces state=%s driver_version=0x%08x",
            caps.qualcomm_shader_interfaces ? "on" : "off", props.properties.driverVersion);
    }
    caps.min_uniform_offset = limits.minUniformBufferOffsetAlignment;
    caps.min_storage_offset = limits.minStorageBufferOffsetAlignment;
    caps.non_coherent_atom = limits.nonCoherentAtomSize;
    caps.timestamp_period = limits.timestampPeriod;
    caps.max_anisotropy = limits.maxSamplerAnisotropy;
    snprintf(caps.name, sizeof(caps.name), "%s", props.properties.deviceName);
    size_t context_pos = strlen(renderer_start_context);
    snprintf(renderer_start_context + context_pos, 2048 - context_pos,
        "RDVK_LOST_CONTEXT gpu=%s driverID=%u driverInfo=%s driverVersion=%u apiVersion=%u\n",
        caps.name, unsigned(driver.driverID), driver.driverInfo, props.properties.driverVersion, props.properties.apiVersion);
    VkPhysicalDeviceExtendedDynamicState3FeaturesEXT eds3{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT};
    VkPhysicalDeviceRobustness2FeaturesEXT robust2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT};
    VkPhysicalDeviceDepthClipEnableFeaturesEXT clip{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT};
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13};
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12};
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f11};
    VkPhysicalDeviceShaderDrawParametersFeatures cdraw{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES};
    VkPhysicalDeviceVulkanMemoryModelFeatures cmemory{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES};
    VkPhysicalDeviceHostQueryResetFeatures cquery{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_QUERY_RESET_FEATURES};
    if (!caps.compat) {
        void** tail = &f13.pNext;
        if (has_extension(extensions, "VK_EXT_depth_clip_enable")) { *tail = &clip; tail = &clip.pNext; }
        if (has_extension(extensions, "VK_EXT_robustness2")) { *tail = &robust2; tail = &robust2.pNext; }
        if (has_extension(extensions, "VK_EXT_extended_dynamic_state3")) *tail = &eds3;
        vk.vkGetPhysicalDeviceFeatures2(physical, &features);
        if (!f13.dynamicRendering || !vk.vkGetInstanceProcAddr(instance, "vkCmdSetCullMode") ||
            !vk.vkGetInstanceProcAddr(instance, "vkCmdSetDepthBiasEnable")) {
            vk.vkDestroyInstance(instance, nullptr); instance = VK_NULL_HANDLE;
            caps.compat = true;
            return init();
        }
    } else {
        features.pNext = &cdraw;
        void** tail = &cdraw.pNext;
        if (app.apiVersion >= VK_API_VERSION_1_2 || has_extension(extensions, "VK_KHR_vulkan_memory_model")) {
            *tail = &cmemory; tail = &cmemory.pNext;
        }
        if (app.apiVersion >= VK_API_VERSION_1_2 || has_extension(extensions, "VK_EXT_host_query_reset")) {
            *tail = &cquery; tail = &cquery.pNext;
        }
        if (has_extension(extensions, "VK_EXT_depth_clip_enable")) { *tail = &clip; clip.pNext = nullptr; }
        vk.vkGetPhysicalDeviceFeatures2(physical, &features);
        f11.shaderDrawParameters = cdraw.shaderDrawParameters;
        f12.vulkanMemoryModel = cmemory.vulkanMemoryModel;
        f12.hostQueryReset = cquery.hostQueryReset;
        /* Forced qualification must not accidentally use features missing on the Maleoon. */
        features.features.dualSrcBlend = features.features.multiViewport = VK_FALSE;
        features.features.shaderInt64 = features.features.shaderFloat64 = VK_FALSE;
        features.features.vertexPipelineStoresAndAtomics = VK_FALSE;
        log("RDVK_COMPAT enabled instance=1.1 shaders=SPIR-V1.3 passes=classic state=baked demote=0 push=0 null=0 maintenance4=0");
    }
    {   /* Hard requirements beyond the version; everything else has a fallback or drops single passes.
         * shaderDrawParameters is optional in Vulkan 1.3 and every packaged vertex shader (462) declares
         * DrawParameters; vulkanMemoryModel is declared by all shaders (mandatory in 1.3, checked anyway). */
        std::string lacking;
        auto need = [&](VkBool32 ok, const char* name) { if (!ok) { if (!lacking.empty()) lacking += ","; lacking += name; } };
        if (caps.compat) {
            /* The needs of the 1.1 profile are shared with the start gate and the launcher (android/gpu/compat_needs.h).
             * The instance above has the surface extensions; the queue is checked below. */
            const FpCompatFacts facts{loader, caps.api, 1, has_extension(extensions, "VK_KHR_swapchain"),
                has_extension(extensions, "VK_KHR_vulkan_memory_model"), f12.vulkanMemoryModel != 0, f11.shaderDrawParameters != 0, 1};
            char missing[256];
            if (fp_compat_missing(&facts, missing, sizeof(missing))) lacking = missing;
        } else {
            need(f13.dynamicRendering, "dynamicRendering");
            need(f13.synchronization2, "synchronization2");
            need(f12.vulkanMemoryModel, "vulkanMemoryModel");
            need(f11.shaderDrawParameters, "shaderDrawParameters");
            need(has_extension(extensions, "VK_KHR_swapchain"), "VK_KHR_swapchain");
        }
        if (!lacking.empty()) { log("RDVK_GPU missing required features: %s (%s)", lacking.c_str(), caps.name); return false; }
    }

    /* Enable exactly what the port uses. */
    VkPhysicalDeviceFeatures& core = features.features;
    VkPhysicalDeviceFeatures want{};
    want.robustBufferAccess = core.robustBufferAccess;
    want.tessellationShader = core.tessellationShader;
    want.geometryShader = core.geometryShader;
    want.depthClamp = core.depthClamp;
    want.depthBiasClamp = core.depthBiasClamp;
    want.samplerAnisotropy = core.samplerAnisotropy;
    want.independentBlend = core.independentBlend;
    want.dualSrcBlend = core.dualSrcBlend;
    want.imageCubeArray = core.imageCubeArray;
    want.fragmentStoresAndAtomics = core.fragmentStoresAndAtomics;
    want.shaderStorageImageWriteWithoutFormat = core.shaderStorageImageWriteWithoutFormat;
    want.shaderStorageImageReadWithoutFormat = core.shaderStorageImageReadWithoutFormat;
    want.shaderImageGatherExtended = core.shaderImageGatherExtended;
    want.textureCompressionASTC_LDR = core.textureCompressionASTC_LDR;
    want.textureCompressionBC = core.textureCompressionBC;
    want.occlusionQueryPrecise = core.occlusionQueryPrecise;
    want.fullDrawIndexUint32 = core.fullDrawIndexUint32;
    want.drawIndirectFirstInstance = core.drawIndirectFirstInstance;
    want.multiDrawIndirect = core.multiDrawIndirect;
    want.shaderSampledImageArrayDynamicIndexing = core.shaderSampledImageArrayDynamicIndexing;
    want.shaderInt16 = core.shaderInt16;
    want.vertexPipelineStoresAndAtomics = core.vertexPipelineStoresAndAtomics;
    caps.tessellation = want.tessellationShader; caps.geometry = want.geometryShader; caps.bc = want.textureCompressionBC;
    caps.astc = want.textureCompressionASTC_LDR; caps.depth_clamp = want.depthClamp; caps.sampler_anisotropy = want.samplerAnisotropy;
    caps.independent_blend = want.independentBlend;
    caps.depth_bias_clamp = want.depthBiasClamp; caps.dual_src_blend = want.dualSrcBlend;
    caps.occlusion_precise = want.occlusionQueryPrecise;
    caps.shader_features =
        (core.tessellationShader ? SHADER_FEATURE_TESSELLATION : 0) | (core.geometryShader ? SHADER_FEATURE_GEOMETRY : 0) |
        (core.shaderStorageImageReadWithoutFormat ? SHADER_FEATURE_READ_WITHOUT_FORMAT : 0) |
        (core.shaderStorageImageWriteWithoutFormat ? SHADER_FEATURE_WRITE_WITHOUT_FORMAT : 0) |
        (f11.shaderDrawParameters ? SHADER_FEATURE_DRAW_PARAMETERS : 0) | (f12.vulkanMemoryModel ? SHADER_FEATURE_MEMORY_MODEL : 0) |
        (f13.shaderDemoteToHelperInvocation ? SHADER_FEATURE_DEMOTE : 0) | (core.imageCubeArray ? SHADER_FEATURE_CUBE_ARRAY : 0) |
        (core.shaderImageGatherExtended ? SHADER_FEATURE_GATHER_EXTENDED : 0) | (core.shaderInt16 ? SHADER_FEATURE_INT16 : 0) |
        (f12.shaderFloat16 ? SHADER_FEATURE_FLOAT16 : 0) | (core.sampleRateShading ? SHADER_FEATURE_SAMPLE_RATE : 0) |
        (core.shaderClipDistance ? SHADER_FEATURE_CLIP_DISTANCE : 0) | (core.shaderCullDistance ? SHADER_FEATURE_CULL_DISTANCE : 0) |
        (core.multiViewport ? SHADER_FEATURE_MULTI_VIEWPORT : 0) | (core.shaderInt64 ? SHADER_FEATURE_INT64 : 0) |
        (core.shaderFloat64 ? SHADER_FEATURE_FLOAT64 : 0);
    {   /* diagnostics: debug.fp.rdvk_shader_mask=0xN hides features to exercise the fallbacks */
        std::string mask = property("debug.fp.rdvk_shader_mask");
        if (!mask.empty()) caps.shader_features &= ~uint32_t(strtoul(mask.c_str(), nullptr, 0));
    }
    want.sampleRateShading = core.sampleRateShading;
    want.shaderClipDistance = core.shaderClipDistance;
    want.shaderCullDistance = core.shaderCullDistance;
    want.multiViewport = core.multiViewport;
    want.shaderInt64 = core.shaderInt64;
    want.shaderFloat64 = core.shaderFloat64;
    core = want;
    VkPhysicalDeviceVulkan11Features w11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    w11.shaderDrawParameters = f11.shaderDrawParameters;
    VkPhysicalDeviceVulkan12Features w12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    w12.hostQueryReset = f12.hostQueryReset;
    caps.host_query_reset = f12.hostQueryReset;
    w12.timelineSemaphore = f12.timelineSemaphore;
    w12.shaderFloat16 = f12.shaderFloat16;
    w12.uniformBufferStandardLayout = f12.uniformBufferStandardLayout;
    w12.scalarBlockLayout = f12.scalarBlockLayout;
    w12.vulkanMemoryModel = f12.vulkanMemoryModel;
    w12.descriptorBindingPartiallyBound = f12.descriptorBindingPartiallyBound;
    w12.samplerFilterMinmax = f12.samplerFilterMinmax;
    w12.samplerMirrorClampToEdge = f12.samplerMirrorClampToEdge;
    VkPhysicalDeviceVulkan13Features w13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    w13.dynamicRendering = VK_TRUE;
    w13.synchronization2 = VK_TRUE;
    w13.maintenance4 = f13.maintenance4;
    w13.shaderDemoteToHelperInvocation = f13.shaderDemoteToHelperInvocation;
    w13.shaderTerminateInvocation = f13.shaderTerminateInvocation;
    w13.robustImageAccess = f13.robustImageAccess;
    w13.shaderZeroInitializeWorkgroupMemory = f13.shaderZeroInitializeWorkgroupMemory;
    features.pNext = &w11; w11.pNext = &w12; w12.pNext = &w13; w13.pNext = nullptr;

    std::vector<const char*> device_extensions = {"VK_KHR_swapchain"};
    if (caps.compat) {
        features.pNext = &cdraw; cdraw.pNext = &cmemory; cmemory.pNext = nullptr;
        /* No aggregate 1.2/1.3 structures or unadvertised features in the compatibility contract. */
        cquery.pNext = nullptr;
        if (cquery.hostQueryReset) cmemory.pNext = &cquery;
        void** tail = cquery.hostQueryReset ? &cquery.pNext : &cmemory.pNext;
        if (has_extension(extensions, "VK_EXT_depth_clip_enable") && clip.depthClipEnable) {
            *tail = &clip; clip.pNext = nullptr;
            device_extensions.push_back("VK_EXT_depth_clip_enable"); caps.depth_clip = true;
        }
        if (app.apiVersion < VK_API_VERSION_1_2) {
            device_extensions.push_back("VK_KHR_vulkan_memory_model");
            if (cquery.hostQueryReset) device_extensions.push_back("VK_EXT_host_query_reset");
        }
    }
    caps.image_format_list = app.apiVersion >= VK_API_VERSION_1_2;
    if (!caps.image_format_list && has_extension(extensions, "VK_KHR_image_format_list")) {
        device_extensions.push_back("VK_KHR_image_format_list"); caps.image_format_list = true;
    }
    caps.sampler_mirror_clamp = app.apiVersion >= VK_API_VERSION_1_2 && w12.samplerMirrorClampToEdge;
    if (!caps.sampler_mirror_clamp && has_extension(extensions, "VK_KHR_sampler_mirror_clamp_to_edge")) {
        device_extensions.push_back("VK_KHR_sampler_mirror_clamp_to_edge"); caps.sampler_mirror_clamp = true;
    }
    caps.rotated_present = !caps.compat && has_extension(extensions, VK_QCOM_ROTATED_COPY_COMMANDS_EXTENSION_NAME);
    if (caps.rotated_present) device_extensions.push_back(VK_QCOM_ROTATED_COPY_COMMANDS_EXTENSION_NAME);
    for (const char* name : {"VK_KHR_load_store_op_none", "VK_EXT_load_store_op_none"})
        if (!caps.compat && !caps.load_store_none && has_extension(extensions, name)) { device_extensions.push_back(name); caps.load_store_none = true; }
    void** chain = &w13.pNext;
    VkPhysicalDeviceRobustness2FeaturesEXT wr2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT};
    if (!caps.compat && has_extension(extensions, "VK_EXT_robustness2") && robust2.nullDescriptor) {
        device_extensions.push_back("VK_EXT_robustness2");
        wr2.nullDescriptor = VK_TRUE;
        *chain = &wr2; chain = &wr2.pNext;
        caps.robustness2_null = true;
    }
    VkPhysicalDeviceDepthClipEnableFeaturesEXT wclip{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT};
    if (!caps.compat && has_extension(extensions, "VK_EXT_depth_clip_enable") && clip.depthClipEnable) {
        device_extensions.push_back("VK_EXT_depth_clip_enable");
        wclip.depthClipEnable = VK_TRUE;
        caps.depth_clip = true;
        *chain = &wclip; chain = &wclip.pNext;
    }
    VkPhysicalDeviceExtendedDynamicState3FeaturesEXT weds3{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT};
    if (!caps.compat && has_extension(extensions, "VK_EXT_extended_dynamic_state3") && (eds3.extendedDynamicState3DepthClampEnable || eds3.extendedDynamicState3DepthClipEnable)) {
        device_extensions.push_back("VK_EXT_extended_dynamic_state3");
        weds3.extendedDynamicState3DepthClampEnable = eds3.extendedDynamicState3DepthClampEnable && want.depthClamp;
        weds3.extendedDynamicState3DepthClipEnable = eds3.extendedDynamicState3DepthClipEnable && wclip.depthClipEnable;
        caps.extended_dynamic_state3_clamp = weds3.extendedDynamicState3DepthClampEnable;
        caps.extended_dynamic_state3_clip = weds3.extendedDynamicState3DepthClipEnable;
        *chain = &weds3; chain = &weds3.pNext;
    }
    if (!caps.compat && has_extension(extensions, "VK_KHR_push_descriptor")) {
        device_extensions.push_back("VK_KHR_push_descriptor");
        caps.push_descriptor = true;
        caps.max_push_descriptors = push.maxPushDescriptors;
    }
    for (const char* name : {"VK_EXT_index_type_uint8", "VK_KHR_index_type_uint8"})
        if (has_extension(extensions, name)) { caps.index_uint8 = false; }  /* not needed by the engine */

    uint32_t families = 0;
    vk.vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, nullptr);
    std::vector<VkQueueFamilyProperties> fam(families);
    vk.vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, fam.data());
    family = UINT32_MAX;
    for (uint32_t i = 0; i < families; ++i)
        if ((fam[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) { family = i; break; }
    if (family == UINT32_MAX) { log("RDVK_GPU no graphics+compute queue"); return false; }
    float priority = 1.0f;
    VkDeviceQueueCreateInfo queue_info{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue_info.queueFamilyIndex = family; queue_info.queueCount = 1; queue_info.pQueuePriorities = &priority;
    VkDeviceCreateInfo device_info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &features};
    device_info.queueCreateInfoCount = 1; device_info.pQueueCreateInfos = &queue_info;
    device_info.enabledExtensionCount = uint32_t(device_extensions.size());
    VkPhysicalDeviceAddressBindingReportFeaturesEXT address_report{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ADDRESS_BINDING_REPORT_FEATURES_EXT};
    if(burst_debug_utils&&!caps.compat&&has_extension(extensions,VK_EXT_DEVICE_ADDRESS_BINDING_REPORT_EXTENSION_NAME)){
        VkPhysicalDeviceFeatures2 check{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&address_report};vk.vkGetPhysicalDeviceFeatures2(physical,&check);
        if(address_report.reportAddressBinding){device_extensions.push_back(VK_EXT_DEVICE_ADDRESS_BINDING_REPORT_EXTENSION_NAME);*chain=&address_report;}
    }
    if(burst_armed){burst_messenger_create(instance);burst_trace_poll();
        log("RDVK_BURST_CONFIG armed=1 debug_utils=%d address_report=%d rate_small_per_second=512 large_unlimited=1",int(burst_debug_utils),int(address_report.reportAddressBinding));}
    device_info.enabledExtensionCount = uint32_t(device_extensions.size());
    device_info.ppEnabledExtensionNames = device_extensions.data();
    r = vk.vkCreateDevice(physical, &device_info, nullptr, &device);
    if (r != VK_SUCCESS) { log("RDVK_GPU vkCreateDevice %s", vk_result(r));burst_messenger_destroy(instance); return false; }
#define RDVK_LOAD_D(name) vk.name = reinterpret_cast<PFN_##name>(vk.vkGetDeviceProcAddr(device, #name));
    RDVK_VK_DEVICE(RDVK_LOAD_D)
#undef RDVK_LOAD_D
    /* This command is promoted in 1.2: never even request the core symbol for a 1.1 contract. */
    vk.vkResetQueryPool = nullptr;
    if (caps.host_query_reset) {
        if (app.apiVersion >= VK_API_VERSION_1_2)
            vk.vkResetQueryPool = reinterpret_cast<PFN_vkResetQueryPool>(vk.vkGetDeviceProcAddr(device, "vkResetQueryPool"));
        else if (std::find_if(device_extensions.begin(), device_extensions.end(), [](const char* ext) {
                     return !strcmp(ext, "VK_EXT_host_query_reset"); }) != device_extensions.end())
            vk.vkResetQueryPool = reinterpret_cast<PFN_vkResetQueryPool>(vk.vkGetDeviceProcAddr(device, "vkResetQueryPoolEXT"));
        if (!vk.vkResetQueryPool) {
            caps.host_query_reset = false;
            log("RDVK_GPU host query reset entry point unavailable; occlusion always visible");
        }
    }
    std::string enabled_extensions;
    for (const char* extension : device_extensions) {
        if (!enabled_extensions.empty()) enabled_extensions += ',';
        enabled_extensions += extension;
    }
    log("RDVK_DEVICE_EXT api=%u.%u.%u count=%u list=%s",
        VK_VERSION_MAJOR(app.apiVersion), VK_VERSION_MINOR(app.apiVersion), VK_VERSION_PATCH(app.apiVersion),
        device_info.enabledExtensionCount, enabled_extensions.c_str());
    log("RDVK_DEVICE_FEATURES memory_model=%u host_query_reset=%u reset_entry=%s",
        unsigned(caps.compat ? cmemory.vulkanMemoryModel : w12.vulkanMemoryModel),
        unsigned(caps.compat ? cquery.hostQueryReset : w12.hostQueryReset),
        vk.vkResetQueryPool ? (app.apiVersion >= VK_API_VERSION_1_2 ? "core" : "ext") : "none");
    burst_install();
    if (caps.compat) {
        /* Fail a forced run immediately if a compatibility call escapes its guarded branch. */
        vk.vkCmdBeginRendering = nullptr; vk.vkCmdEndRendering = nullptr;
        vk.vkCmdPipelineBarrier2 = nullptr; vk.vkCmdBlitImage2 = nullptr;
        vk.vkCmdSetCullMode = nullptr; vk.vkCmdSetFrontFace = nullptr; vk.vkCmdSetPrimitiveTopology = nullptr;
        vk.vkCmdSetViewportWithCount = nullptr; vk.vkCmdSetScissorWithCount = nullptr;
        vk.vkCmdSetDepthTestEnable = nullptr; vk.vkCmdSetDepthWriteEnable = nullptr; vk.vkCmdSetDepthCompareOp = nullptr;
        vk.vkCmdSetDepthBoundsTestEnable = nullptr; vk.vkCmdSetStencilTestEnable = nullptr; vk.vkCmdSetStencilOp = nullptr;
        vk.vkCmdSetDepthBiasEnable = nullptr; vk.vkCmdBindVertexBuffers2 = nullptr;
        vk.vkCmdSetRasterizerDiscardEnable = nullptr; vk.vkCmdSetPrimitiveRestartEnable = nullptr;
        if (caps.host_query_reset && !vk.vkResetQueryPool) caps.host_query_reset = false;
        if (!vk.vkCreateRenderPass || !vk.vkCreateFramebuffer || !vk.vkCmdBeginRenderPass || !vk.vkCmdEndRenderPass) return false;
    }
    if (!shaderlib_open()) {   /* select the asset only after capability negotiation */
        log("RDVK_GPU %s shader library unavailable", caps.compat ? "compat" : "modern");
        return false;
    }
    {
        /* Experiments: run the paths of drivers without push descriptors (4) or nullDescriptor (8). */
        int flags = atoi(property("debug.fp.rdvk_debug").c_str());
        if (flags & 4) { caps.push_descriptor = false; log("RDVK_DEBUG push descriptors off"); }
        if (flags & 8) { caps.robustness2_null = false; log("RDVK_DEBUG null descriptors off (stand-ins)"); }
        /* The Mali-G615 driver (r?? on Vulkan 1.3.247) did not keep dynamic state (cull mode, front
         * face...) across vkCmdBeginRendering: the first draw of a pass that inherited them from the
         * previous pass was culled.  The HUD's mask draws are single draws in their own pass, so the
         * scout portraits vanished and a masked arc showed in the temperature dial.  Re-set the
         * state at every pass on Mali and Qualcomm proprietary (missing UI text/masks);
         * debug.fp.rdvk_dynamic_reset=0|1 overrides. */
        std::string reset = property("debug.fp.rdvk_dynamic_reset");
        /* The launcher's renderer card: PORT_OPTION_FIX_MALI_DYNAMIC_STATE=0 switches the automatic
         * workaround off (unset or 1 = automatic by vendor); the debug property keeps priority. */
        const char* player = getenv("PORT_OPTION_FIX_MALI_DYNAMIC_STATE");
        bool player_off = player && !strcmp(player, "0");
        bool qualcomm = caps.driver_id == VK_DRIVER_ID_QUALCOMM_PROPRIETARY;
        caps.reset_dynamic_per_pass = reset == "1" ||
            (reset != "0" && (qualcomm || (caps.vendor == 0x13b5 && !player_off)));
        if (qualcomm)
            log("RDVK_WORKAROUND name=qualcomm_dynamic_state state=%s reason=%s", caps.reset_dynamic_per_pass ? "on" : "off",
                reset == "1" ? "debug.fp.rdvk_dynamic_reset=1" : reset == "0" ? "debug.fp.rdvk_dynamic_reset=0" : "Qualcomm proprietary driver");
        else if (caps.reset_dynamic_per_pass || caps.vendor == 0x13b5)
            log("RDVK_WORKAROUND name=mali_dynamic_state state=%s reason=%s", caps.reset_dynamic_per_pass ? "on" : "off",
                reset == "1" ? "debug.fp.rdvk_dynamic_reset=1" : reset == "0" ? "debug.fp.rdvk_dynamic_reset=0" :
                player_off ? "player (PORT_OPTION_FIX_MALI_DYNAMIC_STATE=0)" : "ARM Mali driver");
        /* Split rendering instances have no implicit attachment dependency. Qualcomm's UI
         * masks/text need the writes made before an upload/copy/compute split to be visible
         * when the same attachments resume, even though their layouts have not changed.
         * Keep other drivers' default command streams; 0/1 forces this new path off/on. */
        std::string rebind = property("debug.fp.rdvk_attachment_rebind");
        caps.attachment_rebind = rebind == "1" || (rebind != "0" && qualcomm);
        log("RDVK_WORKAROUND name=attachment_rebind state=%s reason=%s", caps.attachment_rebind ? "on" : "off",
            rebind == "1" ? "debug.fp.rdvk_attachment_rebind=1" : rebind == "0" ? "debug.fp.rdvk_attachment_rebind=0" :
            qualcomm ? "Qualcomm proprietary driver" : "driver default");
    }
    if (!caps.push_descriptor) vk.vkCmdPushDescriptorSetKHR = nullptr;
    {
        /* PowerVR: the compiler is not thread safe (external-theories T05 e); everywhere after a
         * crashed native session (safe mode level 1). debug.fp.rdvk_serialize=0|1 overrides. */
        std::string serial = property("debug.fp.rdvk_serialize");
        /* PORT_OPTION_FIX_POWERVR_COMPILER=0 (launcher) switches the PowerVR default off; safe mode
         * level 1 and the debug property still serialize. */
        const char* player = getenv("PORT_OPTION_FIX_POWERVR_COMPILER");
        bool player_off = player && !strcmp(player, "0");
        bool powervr = caps.vendor == 0x1010 && !player_off;
        bool on = serial != "0" && (serial == "1" || powervr || guard_level() >= 1);
        const char* reason = serial == "1" ? "debug.fp.rdvk_serialize=1" : serial == "0" ? "debug.fp.rdvk_serialize=0" :
            powervr ? "PowerVR" : guard_level() >= 1 ? "safe mode level 1" : "player (PORT_OPTION_FIX_POWERVR_COMPILER=0)";
        if (on) serialize_driver(reason);
        if (on || caps.vendor == 0x1010) log("RDVK_WORKAROUND name=powervr_compiler state=%s reason=%s", on ? "on" : "off", reason);
    }
    vk.vkCmdSetDepthClampEnableEXT = reinterpret_cast<PFN_vkCmdSetDepthClampEnableEXT>(vk.vkGetDeviceProcAddr(device, "vkCmdSetDepthClampEnableEXT"));
    vk.vkCmdSetDepthClipEnableEXT = reinterpret_cast<PFN_vkCmdSetDepthClipEnableEXT>(vk.vkGetDeviceProcAddr(device, "vkCmdSetDepthClipEnableEXT"));
    vk.vkGetDeviceQueue(device, family, 0, &queue);
    vk.vkGetPhysicalDeviceMemoryProperties(physical, &memory_properties);
    memory.init(memory_properties, limits.bufferImageGranularity);
    for (uint32_t i = 0; i < memory_properties.memoryTypeCount; ++i)
        log("RDVK_MEMORY_TYPE index=%u heap=%u flags=0x%x heap_flags=0x%x heap_mb=%llu", i, memory_properties.memoryTypes[i].heapIndex,
            unsigned(memory_properties.memoryTypes[i].propertyFlags), unsigned(memory_properties.memoryHeaps[memory_properties.memoryTypes[i].heapIndex].flags),
            (unsigned long long)(memory_properties.memoryHeaps[memory_properties.memoryTypes[i].heapIndex].size >> 20));
    {
        /* PanVK on the Mali kbase kernel (Lenovo TB375FC): a GPU transfer write into a HOST_CACHED staging buffer (the
           save-game photo readback) raises a CSF GPU_SHAREABILITY_FAULT (exception 0x88) and loses the device.
           Staging memory there uses an uncached coherent type. debug.fp.rdvk_staging_cached=1 restores cached, 0 forces uncached. */
        std::string v = property("debug.fp.rdvk_staging_cached");
        bool cached = v.empty() ? caps.driver_id != VK_DRIVER_ID_MESA_PANVK : v != "0";
        memory.set_staging_avoid(cached ? 0 : VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        log("RDVK_STAGING_MEMORY cached=%d reason=%s", cached ? 1 : 0, v.empty() ? "default" : "property");
    }
    stream.init(VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 8ull << 20,
                std::max<VkDeviceSize>({caps.min_uniform_offset, caps.min_storage_offset, 16}));
    staging.init(VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, 32ull << 20, 64);
    for (Frame& f : frames_) {
        VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool.queueFamilyIndex = family;
        vk_check(vk.vkCreateCommandPool(device, &pool, nullptr, &f.pool), "vkCreateCommandPool");
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = f.pool; alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; alloc.commandBufferCount = 2;
        VkCommandBuffer buffers[2];
        vk_check(vk.vkAllocateCommandBuffers(device, &alloc, buffers), "vkAllocateCommandBuffers");
        f.cmd = buffers[0]; f.upload = buffers[1];
        VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vk_check(vk.vkCreateFence(device, &fence, nullptr, &f.fence), "vkCreateFence");
    }
    formats_fallbacks();
    marker_init();
    begin_frame();
    if (caps.vendor == 0x1010 && guard_level() == 0) {
        caps.defer_attachment_transitions = true;
        try {
            submit_thread_ = std::thread([this] { submit_loop(); });
            log("RDVK_QUEUE async=1");
        } catch (const std::system_error& e) {
            log("RDVK_QUEUE synchronous fallback: %s", e.what());
        }
    }
    log("RDVK_FEATURES depth_bias_clamp=%d dual_src_blend=%d depth_clip=%d independent_blend=%d depth_clamp=%d dynamic_reset_per_pass=%d",
        caps.depth_bias_clamp, caps.dual_src_blend, caps.depth_clip, caps.independent_blend, caps.depth_clamp, caps.reset_dynamic_per_pass);
    log("RDVK_SHADER_FEATURES supported=0x%05x (tess geom read_wo_fmt write_wo_fmt draw_params memory_model demote cube_array gather_ext int16 "
        "float16 sample_rate clip cull multi_viewport int64 float64)", caps.shader_features);
    log("RDVK_GPU device=%s vendor=0x%x driver_id=%u api=%u.%u.%u push_descriptors=%d(%u) null_descriptor=%d tessellation=%d "
        "geometry=%d bc=%d astc=%d eds3_clamp=%d eds3_clip=%d",
        caps.name, caps.vendor, caps.driver_id, VK_API_VERSION_MAJOR(caps.api), VK_API_VERSION_MINOR(caps.api), VK_API_VERSION_PATCH(caps.api),
        caps.push_descriptor, caps.max_push_descriptors, caps.robustness2_null, caps.tessellation, caps.geometry, caps.bc, caps.astc,
        caps.extended_dynamic_state3_clamp, caps.extended_dynamic_state3_clip);
    return true;
}

namespace {
uint64_t mono_ns() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return uint64_t(t.tv_sec) * 1000000000ull + uint64_t(t.tv_nsec); }
}

void Gpu::marker_init() {
    if (property("debug.fp.rdvk_marker") == "0") { log("RDVK_MARKER off (fence status polling)"); return; }
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = 64; bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT; bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vk.vkCreateBuffer(device, &bi, nullptr, &done_buf_) != VK_SUCCESS) { done_buf_ = VK_NULL_HANDLE; log("RDVK_MARKER unavailable"); return; }
    VkMemoryRequirements req;
    vk.vkGetBufferMemoryRequirements(device, done_buf_, &req);
    const VkMemoryPropertyFlags vis = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, coh = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                cached = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    int type = -1;
    const VkMemoryPropertyFlags wants[3] = {vis | coh | cached, vis | coh, vis};
    for (VkMemoryPropertyFlags want : wants) {
        for (uint32_t i = 0; i < memory_properties.memoryTypeCount && type < 0; ++i)
            if ((req.memoryTypeBits & (1u << i)) && (memory_properties.memoryTypes[i].propertyFlags & want) == want) type = int(i);
        if (type >= 0) break;
    }
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size; ai.memoryTypeIndex = uint32_t(type < 0 ? 0 : type);
    void* map = nullptr;
    if (type < 0 || vk.vkAllocateMemory(device, &ai, nullptr, &done_mem_) != VK_SUCCESS ||
        vk.vkBindBufferMemory(device, done_buf_, done_mem_, 0) != VK_SUCCESS ||
        vk.vkMapMemory(device, done_mem_, 0, VK_WHOLE_SIZE, 0, &map) != VK_SUCCESS) {
        log("RDVK_MARKER unavailable (fence status polling)");
        vk.vkDestroyBuffer(device, done_buf_, nullptr); done_buf_ = VK_NULL_HANDLE;
        if (done_mem_) { vk.vkFreeMemory(device, done_mem_, nullptr); done_mem_ = VK_NULL_HANDLE; }
        return;
    }
    done_coherent_ = (memory_properties.memoryTypes[type].propertyFlags & coh) != 0;
    done_map_ = static_cast<volatile uint32_t*>(map);
    *done_map_ = 0;
    log("RDVK_MARKER memory_type=%d flags=0x%x %s", type, memory_properties.memoryTypes[type].propertyFlags,
        done_coherent_ ? "coherent" : "invalidated");
}

/* After every command of the submission: its serial (low 32 bits). */
void Gpu::marker_record(VkCommandBuffer cmd, uint64_t serial) {
    if (!done_buf_) return;
    VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    before.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT; before.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &before, 0, nullptr, 0, nullptr);
    vk.vkCmdFillBuffer(cmd, done_buf_, 0, 4, uint32_t(serial));
    VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    after.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; after.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &after, 0, nullptr, 0, nullptr);
}

uint64_t Gpu::marker_done() {
    if (!done_map_) return 0;
    if (!done_coherent_) {
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory = done_mem_; range.size = VK_WHOLE_SIZE;
        vk.vkInvalidateMappedMemoryRanges(device, 1, &range);
    }
    uint32_t low = __atomic_load_n(done_map_, __ATOMIC_ACQUIRE);
    /* Widen against the serial being recorded: every serial in flight is within 2^32 of it. */
    const uint64_t wrap = uint64_t(1) << 32;
    uint64_t done = (serial_ & ~uint64_t(0xFFFFFFFFu)) | low;
    if (done >= serial_) done = done >= wrap ? done - wrap : 0;
    return done;
}

bool Gpu::fence_done(VkFence fence) {
    uint64_t t0 = mono_ns();
    bool done = vk.vkGetFenceStatus(device, fence) == VK_SUCCESS;
    ++sync.status_calls; sync.status_ns += mono_ns() - t0;
    return done;
}

void Gpu::begin_frame() {
    Frame& f = frame();
    wait_submitted(f.serial);
    /* The slot's previous submission must be complete before its fence and pool are reset.  With the
     * marker the fence is asked only once the marker covers the slot (then it is already signalled);
     * otherwise this is a real wait. */
    bool ready = done_map_ ? (marker_done() >= f.serial && fence_done(f.fence)) : fence_done(f.fence);
    if (!ready) {
        uint64_t t0 = mono_ns();
        wait_fence(f.fence, "vkWaitForFences(frame)");
        uint64_t dt = mono_ns() - t0;
        if (dt > 50000) { ++sync.slot_waits; sync.slot_wait_ns += dt; }
    }
    if (f.serial > completed_.load()) completed_.store(f.serial, std::memory_order_release);
    /* Marker can already show a later serial than this slot. Collect every slot, not only the
     * one being recycled: a completed home stays resident until its slot returns otherwise.
     * The recording serial is unsubmitted and is not completed, so it stays. */
    poll();
    collect_garbage();
    stream.frame_done(completed());
    staging.frame_done(completed());
    /* PanVK caches command-buffer BOs in SIX parent-pool lists. RELEASE only cleans two big
     * lists, before command-buffer reset returns the current BOs to those lists. Recreating a
     * completed pool guarantees all lists are destroyed. Opt-in: per-frame cost is unmeasured. */
    static unsigned recreate=unsigned(load_setting("debug.fp.rdvk_pool_recreate",0,2));
    if(next_pool_recreate_||recreate==1||(recreate==2&&burst_mode.load(std::memory_order_relaxed)))recreate_frame_pool(f);
    else vk_check(vk.vkResetCommandPool(device, f.pool, release_driver_pools() ? VK_COMMAND_POOL_RESET_RELEASE_RESOURCES_BIT : 0), "vkResetCommandPool");
    next_pool_recreate_=false;
    f.serial = serial_;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vk_check(vk.vkBeginCommandBuffer(f.cmd, &begin), "vkBeginCommandBuffer");
}

void Gpu::recreate_frame_pool(Frame& f) {
    // begin_frame already waited both host submission and this slot's GPU fence.
    assert(f.serial<=completed()&&f.serial<=submitted_.load(std::memory_order_acquire));
    if(memory_stats_enabled())log("RDVK_POOL_RECREATE phase=begin t_ns=%llu old_serial=%llu current=%llu",(unsigned long long)mono_ns(),(unsigned long long)f.serial,(unsigned long long)serial());
    vk.vkDestroyCommandPool(device,f.pool,nullptr);f.pool=VK_NULL_HANDLE;f.cmd=f.upload=VK_NULL_HANDLE;
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pi.flags=VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;pi.queueFamilyIndex=family;
    vk_check(vk.vkCreateCommandPool(device,&pi,nullptr,&f.pool),"vkCreateCommandPool(recreate)");
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ai.commandPool=f.pool;ai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ai.commandBufferCount=2;
    VkCommandBuffer buffers[2];vk_check(vk.vkAllocateCommandBuffers(device,&ai,buffers),"vkAllocateCommandBuffers(recreate)");
    f.cmd=buffers[0];f.upload=buffers[1];
    if(memory_stats_enabled())log("RDVK_POOL_RECREATE phase=end t_ns=%llu old_serial=%llu current=%llu",(unsigned long long)mono_ns(),(unsigned long long)f.serial,(unsigned long long)serial());
}
unsigned Gpu::trim_scene_pools() {
    auto lock=upload_lock();unsigned count=0;
    for(Frame& f:frames_)if(&f!=&frame()&&f.serial&&f.serial<=completed()){
        // A mapped completion marker can precede fence signalling. Command buffers must have
        // left Vulkan's pending state before their pool is destroyed, not merely finished reads.
        wait_submitted(f.serial);wait_fence(f.fence,"vkWaitForFences(scene trim)");
        recreate_frame_pool(f);++count;
    }
    stream.frame_done(completed());staging.frame_done(completed());
    trim_scene_memory();
    return count;
}
void Gpu::trim_scene_memory() {
    // Called only by the once-per-map-entry checkpoint, with uploads serialized and old
    // submissions complete. No per-city-frame trim, extra submission, texture cap or eviction.
    static const bool rings = property("debug.fp.rdvk_scene_ring_trim") != "0";
    static const bool heap = property("debug.fp.rdvk_scene_heap_trim") != "0";
    uint64_t started = mono_ns(), stream_bytes = 0, upload_bytes = 0;
    if (rings) {
        stream_bytes = stream.trim_completed(completed());
        upload_bytes = staging.trim_completed(completed());
        upload_ring_.store(staging.bytes(), std::memory_order_relaxed);
    }
    int heap_available = 0, heap_result = 0;
    const char* heap_method = "none";
    if (heap) {
        // Dynamic lookup keeps the renderer's API-26 load contract; older libc may lack it.
        using Trim = int (*)(size_t);
        static Trim trim = reinterpret_cast<Trim>(dlsym(RTLD_DEFAULT, "malloc_trim"));
        heap_available = trim != nullptr;
        if (trim) {
            heap_method = "malloc_trim";
            heap_result = trim(0);
        }
#if defined(M_PURGE_ALL) || defined(M_PURGE)
        else {
            // Bionic exposes mallopt purge controls, not malloc_trim. Resolve at
            // runtime to retain the API-26 load contract (M_PURGE_ALL may be newer).
            using Mallopt = int (*)(int, int);
            static Mallopt purge = reinterpret_cast<Mallopt>(dlsym(RTLD_DEFAULT, "mallopt"));
            heap_available = purge != nullptr;
            if (purge) {
#ifdef M_PURGE_ALL
                heap_method = "mallopt(M_PURGE_ALL)";
                heap_result = purge(M_PURGE_ALL, 0);
#endif
#ifdef M_PURGE
                if (!heap_result) {
                    heap_method = "mallopt(M_PURGE)";
                    heap_result = purge(M_PURGE, 0);
                }
#endif
            }
        }
#endif
    }
    log("RDVK_SCENE_MEMORY rings=%d stream_released_kb=%llu upload_released_kb=%llu heap=%d heap_available=%d heap_result=%d heap_method=%s elapsed_us=%llu garbage_kb=%llu",
        int(rings), (unsigned long long)(stream_bytes >> 10), (unsigned long long)(upload_bytes >> 10),
        int(heap), heap_available, heap_result, heap_method, (unsigned long long)((mono_ns() - started) / 1000),
        (unsigned long long)(pending_garbage() >> 10));
}
void Gpu::upload(std::function<void(VkCommandBuffer)> record, uint64_t bytes) {
    uploads_.push_back(UploadJob{VK_NULL_HANDLE, VK_NULL_HANDLE, VkBufferCopy{}, std::move(record)});
    upload_bytes_+=bytes;upload_pending_.store(upload_bytes_);staging.note_pending(upload_bytes_);upload_ring_.store(staging.bytes());
    if(fp_c3_load_pressure(upload_bytes_,0,load_upload_limit()))drain_uploads();
}

void Gpu::upload_copy(VkBuffer src, VkBuffer dst, const VkBufferCopy& region) {
    uploads_.push_back(UploadJob{src, dst, region, nullptr});
    upload_bytes_+=region.size;upload_pending_.store(upload_bytes_);staging.note_pending(upload_bytes_);upload_ring_.store(staging.bytes());
    if(fp_c3_load_pressure(upload_bytes_,0,load_upload_limit()))drain_uploads();
}
void Gpu::upload_reserve(uint64_t bytes) {
    if(!uploads_.empty()&&fp_c3_load_pressure(upload_bytes_,bytes,load_upload_limit()))drain_uploads();
}
void Gpu::drain_uploads() {
    if(uploads_.empty())return;
    log_load("upload_pressure_begin");
    /* Only upload jobs and their ring belong to this lock. Never submit a render command pool
     * from a loader thread. Waiting prior host submissions preserves queue order. */
    wait_submissions();
    VkCommandPool pool=VK_NULL_HANDLE;VkCommandBuffer cmd=VK_NULL_HANDLE;VkFence fence=VK_NULL_HANDLE;
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pi.queueFamilyIndex=family;
    vk_check(vk.vkCreateCommandPool(device,&pi,nullptr,&pool),"vkCreateCommandPool(load uploads)");
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ai.commandPool=pool;ai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ai.commandBufferCount=1;
    vk_check(vk.vkAllocateCommandBuffers(device,&ai,&cmd),"vkAllocateCommandBuffers(load uploads)");
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};vk_check(vk.vkCreateFence(device,&fi,nullptr,&fence),"vkCreateFence(load uploads)");
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};bi.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vk_check(vk.vkBeginCommandBuffer(cmd,&bi),"vkBeginCommandBuffer(load uploads)");
    for(UploadJob& job:uploads_)if(job.record)job.record(cmd);else vk.vkCmdCopyBuffer(cmd,job.src,job.dst,1,&job.region);
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT;
    vk.vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,1,&barrier,0,nullptr,0,nullptr);
    vk_check(vk.vkEndCommandBuffer(cmd),"vkEndCommandBuffer(load uploads)");
    upload_immediate(cmd,fence); /* queue lock + completion fence before freeing ANY staging */
    uploads_.clear();upload_bytes_=0;upload_pending_.store(0);staging.note_pending(0);staging.reset_uploads();upload_ring_.store(0);++upload_drains_;
    vk.vkDestroyFence(device,fence,nullptr);vk.vkDestroyCommandPool(device,pool,nullptr);
    log_load("upload_pressure_end");
}

void Gpu::wait_fence(VkFence fence, const char* what) {
    unsigned interrupted = 0, timeouts = 0;
    for (;;) {
        VkResult r = vk.vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
        if (r == VK_SUCCESS) return;
        /* Mali returns VK_ERROR_INITIALIZATION_FAILED when a signal interrupts the wait (ppoll is
         * not restarted; external-theories T05 a, from Skyline's fence_cycle.h via doom-port). */
        if (r == VK_ERROR_INITIALIZATION_FAILED && ++interrupted <= 1000) {
            if (interrupted <= 4) log("RDVK_WAIT_RETRY %s interrupted (VK_ERROR_INITIALIZATION_FAILED) retry=%u", what, interrupted);
            continue;
        }
        /* An unbounded wait that times out: a GPU hang (Turnip/KGSL) unless it clears. */
        if (r == VK_TIMEOUT && ++timeouts <= 3 && vk.vkGetFenceStatus(device, fence) != VK_ERROR_DEVICE_LOST) {
            log("RDVK_WAIT_RETRY %s VK_TIMEOUT retry=%u", what, timeouts);
            continue;
        }
        renderer_stop(true, "%s failed: %d %s (GPU hang or device lost)", what, int(r), vk_result(r));
    }
}

void Gpu::submit(VkSemaphore wait, VkPipelineStageFlags wait_stage, VkSemaphore signal, std::function<void()> present) {
    Frame& f = frame();
    Submission job;
    job.wait = wait; job.wait_stage = wait_stage; job.signal = signal; job.fence = f.fence;
    job.serial = serial_;
    job.present = std::move(present);
    {
        std::lock_guard lock(upload_mutex_);
        if (!uploads_.empty()) {
            VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            vk_check(vk.vkBeginCommandBuffer(f.upload, &begin), "vkBeginCommandBuffer(upload)");
            for (UploadJob& job : uploads_) {
                if (job.record) job.record(f.upload);
                else vk.vkCmdCopyBuffer(f.upload, job.src, job.dst, 1, &job.region);
            }
            uploads_.clear();
            upload_bytes_=0;upload_pending_.store(0);staging.note_pending(0);upload_ring_.store(staging.bytes());
            /* Uploads finish before any command of the frame reads them. */
            VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
            vk.vkCmdPipelineBarrier(f.upload, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
            vk_check(vk.vkEndCommandBuffer(f.upload), "vkEndCommandBuffer(upload)");
            job.buffers[job.count++] = f.upload;
        }
        marker_record(f.cmd, serial_);
        vk_check(vk.vkEndCommandBuffer(f.cmd), "vkEndCommandBuffer");
        job.buffers[job.count++] = f.cmd;
        stream.frame_end(serial_);
        staging.frame_end(serial_);
        vk_check(vk.vkResetFences(device, 1, &f.fence), "vkResetFences");
        if (submit_thread_.joinable()) {
            {
                std::lock_guard queue_lock(submissions_mutex_);
                assert(submissions_.size() < FRAMES);
                submissions_.push_back(std::move(job));
            }
            submissions_ready_.notify_all();
        } else {
            submit_now(job);
            submitted_.store(job.serial, std::memory_order_release);
        }
        ++serial_;
        begin_frame();
    }
}

void Gpu::upload_immediate(VkCommandBuffer command, VkFence fence) {
    VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    info.commandBufferCount = 1; info.pCommandBuffers = &command;
    { std::lock_guard lock(queue_mutex_); vk_check(vk.vkQueueSubmit(queue, 1, &info, fence), "vkQueueSubmit(initial upload)");++immediate_count_; }
    wait_fence(fence, "vkWaitForFences(initial upload)");
}

void Gpu::submit_now(Submission& job) {
    VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    info.commandBufferCount = job.count; info.pCommandBuffers = job.buffers;
    if (job.wait) {
        info.waitSemaphoreCount = 1; info.pWaitSemaphores = &job.wait; info.pWaitDstStageMask = &job.wait_stage;
    }
    if (job.signal) { info.signalSemaphoreCount = 1; info.pSignalSemaphores = &job.signal; }
    std::lock_guard lock(queue_mutex_);
    if (trace_submissions_)
        log("RDVK_SUBMIT begin serial=%llu upload=%d present=%d", (unsigned long long)job.serial, job.count > 1, bool(job.present));
    uint64_t t0 = mono_ns();
    renderer_submit_attempt.store(job.serial, std::memory_order_relaxed);
    vk_check(vk.vkQueueSubmit(queue, 1, &info, job.fence), "vkQueueSubmit");
    uint64_t t1 = mono_ns();
    ++sync.submits; sync.submit_ns += t1 - t0;
    ++submission_count_;
    if (trace_submissions_) {
        VkResult result = vk.vkWaitForFences(device, 1, &job.fence, VK_TRUE, 5000000000ull);
        log("RDVK_SUBMIT end serial=%llu wait_ms=%.3f result=%s", (unsigned long long)job.serial, (mono_ns() - t1) / 1e6, vk_result(result));
        vk_check(result, "vkWaitForFences(submission trace)");
        t1 = mono_ns();
    }
    if (job.present) { job.present(); ++present_count_;sync.present_ns += mono_ns() - t1; }
}

void Gpu::submit_loop() {
    fp_native_worker("vulkan-submit", 0);
    pthread_setname_np(pthread_self(), "rdvk-queue");
    std::unique_lock lock(submissions_mutex_);
    for (;;) {
        submissions_ready_.wait(lock, [&] { return submission_stop_ || !submissions_.empty(); });
        if (submissions_.empty()) return;
        Submission job = std::move(submissions_.front());
        submissions_.pop_front();
        lock.unlock();
        submit_now(job);
        lock.lock();
        submitted_.store(job.serial, std::memory_order_release);
        submissions_ready_.notify_all();
    }
}

void Gpu::wait_submitted(uint64_t serial) {
    if (serial <= submitted_.load(std::memory_order_acquire)) return;
    std::unique_lock lock(submissions_mutex_);
    submissions_ready_.wait(lock, [&] { return serial <= submitted_.load(std::memory_order_acquire); });
}

void Gpu::wait_submissions() { wait_submitted(serial_ - 1); }

void Gpu::wait_idle() {
    wait_submissions();
    std::lock_guard lock(queue_mutex_);
    vk.vkDeviceWaitIdle(device);
}

void Gpu::stop_submit_thread() {
    if (!submit_thread_.joinable()) return;
    { std::lock_guard lock(submissions_mutex_); submission_stop_ = true; }
    submissions_ready_.notify_all();
    submit_thread_.join();
    submission_stop_ = false;
}

void Gpu::wait_serial(uint64_t serial) {
    if (serial <= completed()) return;
    if (serial >= serial_) submit();  /* the commands are still being recorded */
    assert(serial < serial_);
    wait_submitted(serial);
    if (done_map_) {
        uint64_t m = marker_done();
        if (m >= serial) { if (m > completed()) completed_.store(m, std::memory_order_release); return; }
    }
    uint64_t t0 = mono_ns();
    for (Frame& f : frames_)
        if (f.serial == serial || (f.serial > completed() && f.serial <= serial))
            wait_fence(f.fence, "vkWaitForFences(serial)");
    uint64_t dt = mono_ns() - t0;
    if (dt > 50000) { ++sync.fence_waits; sync.fence_wait_ns += dt; }
    poll();
    completed_.store(std::max(completed(), serial), std::memory_order_release);
}

void Gpu::defer(std::function<void()> destroy, uint64_t bytes) {
    std::lock_guard lock(garbage_mutex_);
    uint64_t tag=serial_.load(std::memory_order_acquire);
    frames_[tag%frame_slots()].garbage.push_back(Frame::Garbage{std::move(destroy),bytes,tag});
    garbage_bytes_.fetch_add(bytes);garbage_count_.fetch_add(1);
}
bool Gpu::recording_thread(bool claim) {
    static thread_local char identity;
    uintptr_t self=reinterpret_cast<uintptr_t>(&identity);
    if(claim)recording_thread_.store(self,std::memory_order_release);
    return recording_thread_.load(std::memory_order_acquire)==self;
}
void Gpu::retire_garbage(Frame& f,uint64_t done) {
    std::vector<Frame::Garbage> retired;
    {std::lock_guard lock(garbage_mutex_);
        /* Index walk: moving a std::function inside the same vector must not drop a later entry.
         * A serial still being recorded, or not yet completed, stays until a later collect. */
        uint64_t recording=serial_.load(std::memory_order_acquire);
        std::vector<Frame::Garbage> keep;
        keep.reserve(f.garbage.size());
        for(Frame::Garbage& g:f.garbage){
            if(g.serial<=done&&g.serial<recording)retired.push_back(std::move(g));
            else keep.push_back(std::move(g));
        }
        f.garbage.swap(keep);}
    for(auto& g:retired){g.destroy();garbage_bytes_.fetch_sub(g.bytes);garbage_count_.fetch_sub(1);}
}
void Gpu::collect_garbage() {
    uint64_t done=completed();for(Frame& f:frames_)retire_garbage(f,done);
}
void Gpu::log_load(const char* reason) {
    if(!memory_stats_enabled())return;
    log("RDVK_LOAD reason=%s t_ns=%llu serial=%llu completed=%llu submits=%llu immediate_submits=%llu presents=%llu garbage_kb=%llu garbage_count=%llu upload_pending_kb=%llu upload_ring_kb=%llu upload_drains=%llu limits_mb=%llu/%llu image_edge=%u frame_slots=%u batch_ops=%u",
        reason,(unsigned long long)mono_ns(),(unsigned long long)serial_,(unsigned long long)completed(),
        (unsigned long long)submission_count_.load(),(unsigned long long)immediate_count_.load(),(unsigned long long)present_count_.load(),
        (unsigned long long)(pending_garbage()>>10),(unsigned long long)garbage_count_.load(),
        (unsigned long long)(upload_pending_.load()>>10),(unsigned long long)(upload_ring_.load()>>10),
        (unsigned long long)upload_drains_.load(),(unsigned long long)(load_upload_limit()>>20),
        (unsigned long long)(load_garbage_limit()>>20),load_image_edge(),frame_slots(),load_batch_ops());
}

void Gpu::poll() {
    ++sync.poll_calls;
    uint64_t done = completed();
    if (done_map_) {
        uint64_t m = marker_done();
        if (m > done) completed_.store(m, std::memory_order_release);
        return;
    }
    uint64_t submitted = submitted_.load(std::memory_order_acquire);
    for (Frame& f : frames_)
        if (f.serial > done && f.serial <= submitted && fence_done(f.fence)) done = std::max(done, f.serial);
    if (done > completed()) completed_.store(done, std::memory_order_release);
}

void Gpu::destroy() {
    if (!device) return;
    stop_submit_thread();
    pipeline_cache_wait_and_save();
    wait_idle();
    for (Frame& f : frames_) {
        for (auto& g : f.garbage) g.destroy();
        f.garbage.clear();
        vk.vkDestroyFence(device, f.fence, nullptr);
        vk.vkDestroyCommandPool(device, f.pool, nullptr);
    }
    stream.destroy();
    if (caps.compat) compat_render_destroy();
    staging.destroy();
    memory.destroy();
    if (done_buf_) { vk.vkDestroyBuffer(device, done_buf_, nullptr); done_buf_ = VK_NULL_HANDLE; }
    if (done_mem_) { vk.vkFreeMemory(device, done_mem_, nullptr); done_mem_ = VK_NULL_HANDLE; done_map_ = nullptr; }
    vk.vkDestroyDevice(device, nullptr);
    burst_messenger_destroy(instance);
    vk.vkDestroyInstance(instance, nullptr);
    device = VK_NULL_HANDLE;
}
}  // namespace rdvk
