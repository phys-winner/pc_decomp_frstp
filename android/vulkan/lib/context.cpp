#include "stability.h"
#include "context.h"
#include <algorithm>
#include <cstdlib>
#include <deque>
#include <cstring>
#include <dlfcn.h>
#include "geometry.h"
#include "pipeline.h"
#include "compat_render.h"
#include "rdvk.h"
#include "../ui_texture_shrink.h"

namespace rdvk {
Context g_ctx;

namespace {
enum Dirty : uint64_t {
    D_PIPELINE = 1, D_VIEWPORT = 2, D_SCISSOR = 4, D_RASTER = 8, D_DEPTH = 16, D_BLEND = 32, D_VB = 64, D_IB = 128,
    D_TOPOLOGY = 256, D_DESCRIPTORS = 512, D_LAYOUT = 1024, D_ALL = ~0ull
};

/* Pending barriers, flushed as one vkCmdPipelineBarrier. */
struct Barriers {
    std::vector<VkImageMemoryBarrier> images;
    VkPipelineStageFlags src = 0, dst = 0;
    VkAccessFlags memory_src = 0, memory_dst = 0;
    void flush(VkCommandBuffer cmd) {
        if (images.empty() && !memory_src) return;
        VkMemoryBarrier mem{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mem.srcAccessMask = memory_src; mem.dstAccessMask = memory_dst;
        vk.vkCmdPipelineBarrier(cmd, src ? src : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, dst ? dst : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
                                memory_src ? 1 : 0, &mem, 0, nullptr, uint32_t(images.size()), images.data());
        images.clear(); src = dst = 0; memory_src = memory_dst = 0;
    }
};
Barriers barriers;

constexpr VkPipelineStageFlags SHADERS = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT |
    VK_PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
constexpr VkPipelineStageFlags DEPTH_STAGES = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;

void layout_access(VkImageLayout layout, bool source, VkPipelineStageFlags& stage, VkAccessFlags& access) {
    switch (layout) {
    case VK_IMAGE_LAYOUT_UNDEFINED: stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT; access = 0; break;
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
        stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        access = source ? VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT : (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
        break;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
        stage = DEPTH_STAGES;
        access = source ? VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT
                        : (VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
        break;
    case VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL:
    case VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL:
        stage = DEPTH_STAGES | SHADERS;
        access = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        if (!source) access |= VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_SHADER_READ_BIT;
        break;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
        stage = DEPTH_STAGES | SHADERS;
        access = source ? 0 : (VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_SHADER_READ_BIT);
        break;
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL: stage = SHADERS; access = source ? 0 : VK_ACCESS_SHADER_READ_BIT; break;
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL: stage = VK_PIPELINE_STAGE_TRANSFER_BIT; access = source ? 0 : VK_ACCESS_TRANSFER_READ_BIT; break;
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL: stage = VK_PIPELINE_STAGE_TRANSFER_BIT; access = VK_ACCESS_TRANSFER_WRITE_BIT; break;
    case VK_IMAGE_LAYOUT_GENERAL:
        stage = SHADERS | VK_PIPELINE_STAGE_TRANSFER_BIT;
        access = source ? (VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT) : (VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
        break;
    case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR: stage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT; access = 0; break;
    default: stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT; access = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT; break;
    }
}

VkPrimitiveTopology vk_topology(uint32_t t, uint32_t* klass, uint32_t* points) {
    *points = 0;
    switch (t) {
    case 1: *klass = 0; return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    case 2: *klass = 1; return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case 3: *klass = 1; return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    case 5: *klass = 2; return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case 10: *klass = 1; return VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY;
    case 11: *klass = 1; return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY;
    case 12: *klass = 2; return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY;
    case 13: *klass = 2; return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY;
    default:
        if (t >= 33 && t <= 64) { *klass = 3; *points = t - 32; return VK_PRIMITIVE_TOPOLOGY_PATCH_LIST; }
        *klass = 2; return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    }
}
VkStencilOp stencil_op(uint32_t op) {
    switch (op) {
    case 2: return VK_STENCIL_OP_ZERO; case 3: return VK_STENCIL_OP_REPLACE; case 4: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
    case 5: return VK_STENCIL_OP_DECREMENT_AND_CLAMP; case 6: return VK_STENCIL_OP_INVERT; case 7: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
    case 8: return VK_STENCIL_OP_DECREMENT_AND_WRAP; default: return VK_STENCIL_OP_KEEP;
    }
}
bool is_depth_texture(const Texture* t) { return t->aspect != VK_IMAGE_ASPECT_COLOR_BIT; }

bool writable_attachment_layout(VkImageLayout layout) {
    return layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL || layout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL ||
           layout == VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL || layout == VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL;
}

VkImageLayout depth_view_layout(const View& view) {
    bool has_stencil = (view.texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT) != 0;
    if (view.read_only_depth)
        return has_stencil && !view.read_only_stencil ? VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL
                                                     : VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    return has_stencil && view.read_only_stencil ? VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL
                                                : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
}

bool srv_layout_matches(const View& view, VkImageLayout layout) {
    const Texture* t = view.texture;
    const auto& range = view.range;
    if (t->layout(range.baseMipLevel, range.baseArrayLayer) != layout) return false;
    if ((range.levelCount == 1 && range.layerCount == 1) || !gpu.caps.defer_attachment_transitions ||
        !(t->bind & (d3d::BIND_RENDER_TARGET | d3d::BIND_DEPTH_STENCIL))) return true;
    /* A render pass may have written a later mip or array layer of this SRV. */
    for (uint32_t layer = range.baseArrayLayer; layer < range.baseArrayLayer + range.layerCount; ++layer)
        for (uint32_t mip = range.baseMipLevel; mip < range.baseMipLevel + range.levelCount; ++mip)
            if (t->layout(mip, layer) != layout) return false;
    return true;
}

/* Last values set in the current command buffer (dynamic state). */
struct DynamicCache {
    VkCullModeFlags cull = ~0u; VkFrontFace front = VK_FRONT_FACE_MAX_ENUM;
    VkBool32 bias_enable = 2; float bias[3] = {-1, -1, -1};
    VkBool32 depth_test = 2, depth_write = 2, stencil_test = 2; VkCompareOp depth_op = VK_COMPARE_OP_MAX_ENUM;
    uint32_t stencil_hash = ~0u, stencil_ref = ~0u;
    VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_MAX_ENUM;
    float blend[4] = {-1, -1, -1, -1};
    VkViewport viewport{}; VkRect2D scissor{};
    bool viewport_valid = false, scissor_valid = false;
    /* Vertex and index buffers last bound: the engine sets the same buffers again for most draws
     * (each set marks them dirty), and an unchanged bind still costs the driver a state update. */
    uint32_t vb_count = ~0u; VkBuffer vb_buffer[MAX_VB] = {}; VkDeviceSize vb_offset[MAX_VB] = {}, vb_stride[MAX_VB] = {};
    VkBuffer ib_buffer = VK_NULL_HANDLE; VkDeviceSize ib_offset = ~VkDeviceSize(0); VkIndexType ib_type = VK_INDEX_TYPE_MAX_ENUM;
};
DynamicCache dyn;

/* Descriptors pushed in the current command buffer (per layout entry). */
struct PushedEntry { uint64_t a = 0, b = 0, c = 0; };
const PipelineLayout* pushed_layout = nullptr;
VkPipelineBindPoint pushed_point = VK_PIPELINE_BIND_POINT_MAX_ENUM;
PushedEntry pushed[64];

/* Descriptor pools for layouts above the push limit, one per frame slot. */
struct PoolSlot { std::vector<VkDescriptorPool> pools; size_t next = 0; uint64_t serial = 0; };
PoolSlot pool_slots[Gpu::FRAMES];
VkDescriptorSet allocate_set(VkDescriptorSetLayout layout) {
    PoolSlot& slot = pool_slots[gpu.frame_slot()];
    if (slot.serial != gpu.serial()) {
        // Gpu::begin_frame has waited for this frame slot's previous submission.
        if (release_driver_pools()) {
            if(memory_stats_enabled()&&!slot.pools.empty()&&first_time("driver_pool_release"))
                log("RDVK_DRIVER_POOLS release=1 descriptor_pools=%zu command_reset_release=1",slot.pools.size());
            for(VkDescriptorPool p:slot.pools)vk.vkDestroyDescriptorPool(gpu.device,p,nullptr);
            slot.pools.clear();
        } else for (VkDescriptorPool p : slot.pools) vk.vkResetDescriptorPool(gpu.device, p, 0);
        slot.next = 0; slot.serial = gpu.serial();
    }
    for (;;) {
        if (slot.next == slot.pools.size()) {
            VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 8192}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 8192},
                                            {VK_DESCRIPTOR_TYPE_SAMPLER, 8192}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2048},
                                            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1024}, {VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1024},
                                            {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1024}};
            VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            info.maxSets = 1024; info.poolSizeCount = 7; info.pPoolSizes = sizes;
            VkDescriptorPool pool;
            vk_check(vk.vkCreateDescriptorPool(gpu.device, &info, nullptr, &pool), "vkCreateDescriptorPool");
            slot.pools.push_back(pool);
        }
        VkDescriptorSetAllocateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        info.descriptorPool = slot.pools[slot.next]; info.descriptorSetCount = 1; info.pSetLayouts = &layout;
        VkDescriptorSet set;
        if (vk.vkAllocateDescriptorSets(gpu.device, &info, &set) == VK_SUCCESS) return set;
        ++slot.next;
    }
}

VkBuffer dummy_buffer = VK_NULL_HANDLE;
Allocation dummy_memory;
/* Stand-ins for unbound SRV/UAV slots where the driver has no robustness2 nullDescriptor (the
 * Mali-G615 driver of the Lenovo tablet, Vulkan 1.3.247, crashed in vkUpdateDescriptorSets on a
 * VK_NULL_HANDLE view): zeroed 1x1 images of every view type in GENERAL layout and a texel view of
 * the zeroed buffer, as DXVK does. */
struct Dummies {
    VkImage image[3] = {};          /* 1D, 2D (6 layers, cube compatible), 3D */
    Allocation memory[3];
    VkImageView view[7] = {};       /* by VkImageViewType */
    VkBufferView texel = VK_NULL_HANDLE;
} dummies;

VkImageView dummy_view(VkImageViewType type) {
    if (gpu.caps.robustness2_null) return VK_NULL_HANDLE;
    VkImageView v = unsigned(type) < 7 ? dummies.view[type] : VK_NULL_HANDLE;
    return v ? v : dummies.view[VK_IMAGE_VIEW_TYPE_2D];
}
VkBufferView dummy_texel() { return gpu.caps.robustness2_null ? VK_NULL_HANDLE : dummies.texel; }

void create_dummies() {
    if (gpu.caps.robustness2_null) return;
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    VkFormatProperties props{};
    vk.vkGetPhysicalDeviceFormatProperties(gpu.physical, format, &props);
    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (props.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    const VkImageType types[3] = {VK_IMAGE_TYPE_1D, VK_IMAGE_TYPE_2D, VK_IMAGE_TYPE_3D};
    for (int i = 0; i < 3; ++i) {
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = types[i];
        info.format = format;
        info.extent = VkExtent3D{1, 1, 1};
        info.mipLevels = 1;
        info.arrayLayers = i == 1 ? 6 : 1;
        if (i == 1) info.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = usage;
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        vk_check(vk.vkCreateImage(gpu.device, &info, nullptr, &dummies.image[i]), "vkCreateImage(dummy)");
        VkMemoryRequirements req;
        vk.vkGetImageMemoryRequirements(gpu.device, dummies.image[i], &req);
        dummies.memory[i] = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
        vk_check(vk.vkBindImageMemory(gpu.device, dummies.image[i], dummies.memory[i].memory, dummies.memory[i].offset), "bind dummy image");
    }
    struct { VkImageViewType type; int image; uint32_t layers; } views[] = {
        {VK_IMAGE_VIEW_TYPE_1D, 0, 1}, {VK_IMAGE_VIEW_TYPE_1D_ARRAY, 0, 1}, {VK_IMAGE_VIEW_TYPE_2D, 1, 1},
        {VK_IMAGE_VIEW_TYPE_2D_ARRAY, 1, 1}, {VK_IMAGE_VIEW_TYPE_CUBE, 1, 6}, {VK_IMAGE_VIEW_TYPE_CUBE_ARRAY, 1, 6},
        {VK_IMAGE_VIEW_TYPE_3D, 2, 1}};
    for (const auto& v : views) {
        VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        info.image = dummies.image[v.image];
        info.viewType = v.type;
        info.format = format;
        info.subresourceRange = VkImageSubresourceRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, v.layers};
        if (vk.vkCreateImageView(gpu.device, &info, nullptr, &dummies.view[v.type]) != VK_SUCCESS) dummies.view[v.type] = VK_NULL_HANDLE;
    }
    VkBufferViewCreateInfo texel{VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO};
    texel.buffer = dummy_buffer;
    texel.format = VK_FORMAT_R32_UINT;
    texel.range = 65536;
    if (vk.vkCreateBufferView(gpu.device, &texel, nullptr, &dummies.texel) != VK_SUCCESS) dummies.texel = VK_NULL_HANDLE;
    /* Zero and GENERAL, before the first frame. */
    auto lock = gpu.upload_lock();
    gpu.upload([](VkCommandBuffer cmd) {
        for (int i = 0; i < 3; ++i) {
            VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, i == 1 ? 6u : 1u};
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = dummies.image[i]; b.subresourceRange = range;
            vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
            VkClearColorValue zero{};
            vk.vkCmdClearColorImage(cmd, dummies.image[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
            b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
            b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        }
    });
    log("RDVK_NULL_DESCRIPTORS stand-ins: no robustness2 nullDescriptor on this driver (storage=%d)", (usage & VK_IMAGE_USAGE_STORAGE_BIT) ? 1 : 0);
}
}  // namespace

void Context::init() {
    gpu.recording_thread(true);
    VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    s.magFilter = s.minFilter = VK_FILTER_LINEAR; s.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    s.addressModeU = s.addressModeV = s.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    s.maxLod = VK_LOD_CLAMP_NONE;
    vk_check(vk.vkCreateSampler(gpu.device, &s, nullptr, &default_sampler_), "vkCreateSampler(default)");
    VkBufferCreateInfo b{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    b.size = 65536;
    b.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
              VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT;
    vk_check(vk.vkCreateBuffer(gpu.device, &b, nullptr, &dummy_buffer), "vkCreateBuffer(dummy)");
    VkMemoryRequirements req;
    vk.vkGetBufferMemoryRequirements(gpu.device, dummy_buffer, &req);
    dummy_memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0);
    vk_check(vk.vkBindBufferMemory(gpu.device, dummy_buffer, dummy_memory.memory, dummy_memory.offset), "bind dummy");
    memset(dummy_memory.mapped, 0, 65536);
    create_dummies();
    viewport_ = d3d::VIEWPORT{0, 0, 1, 1, 0, 1};
}

Slice Context::stream_slice(VkDeviceSize bytes) { return gpu.stream.allocate((bytes + 15) & ~VkDeviceSize(15)); }

/* ------------------------------------------------------------------ state setters */
std::atomic<uint64_t> g_layout_epoch{1};
void Context::set_shader(Stage stage, Shader* shader) { if (shader_[stage] != shader) { shader_[stage] = shader; dirty_ |= D_PIPELINE | D_DESCRIPTORS | D_LAYOUT; ++srv_epoch_; } }

/* Pipeline layouts by shader combination, without building the binding list per draw. */
const PipelineLayout* Context::layout_for(const Shader* const* shaders, uint32_t count, bool compute) {
    LayoutKey key{};
    for (uint32_t i = 0; i < count && i < 5; ++i) key.shader[i] = shaders[i];
    key.compute = compute;
    auto found = layout_cache_.find(key);
    if (found != layout_cache_.end()) return found->second;
    const PipelineLayout* layout = pipeline_layout(shaders, count, compute);
    layout_cache_.emplace(key, layout);
    return layout;
}
void Context::set_constant_buffer(Stage stage, uint32_t slot, Buffer* b) { if (slot < MAX_CB) { stage_[stage].cb[slot] = b; dirty_ |= D_DESCRIPTORS; } }
void Context::set_srv(Stage stage, uint32_t slot, View* v) {
    if (slot < MAX_SRV) ensure_font_view(v);
    if (slot < MAX_SRV) { if (stage_[stage].srv[slot] != v) ++srv_epoch_; stage_[stage].srv[slot] = v; dirty_ |= D_DESCRIPTORS; }
}
void Context::set_sampler(Stage stage, uint32_t slot, Sampler* s) { if (slot < MAX_SAMPLER) { stage_[stage].sampler[slot] = s; dirty_ |= D_DESCRIPTORS; } }
void Context::set_uav(uint32_t slot, View* v) { if (slot < MAX_UAV) { uav_[slot] = v; dirty_ |= D_DESCRIPTORS; } }
void Context::set_vertex_buffer(uint32_t slot, Buffer* b, uint32_t offset, uint32_t stride) {
    if (slot >= MAX_VB) return;
    vb_[slot] = VertexBinding{b, offset, stride};
    dirty_ |= D_VB;
}
void Context::set_index_buffer(Buffer* b, uint32_t dxgi, uint32_t offset) { ib_ = b; ib_format_ = dxgi; ib_offset_ = offset; dirty_ |= D_IB; }
void Context::set_input_layout(InputLayout* l) { if (layout_ != l) { layout_ = l; dirty_ |= D_PIPELINE; } }
void Context::set_topology(uint32_t t) { if (topology_ != t) { topology_ = t; dirty_ |= D_TOPOLOGY | D_PIPELINE; } }
void Context::set_blend(BlendState* s, const float factor[4], uint32_t mask) {
    if (blend_ != s || sample_mask_ != mask) dirty_ |= D_PIPELINE;
    blend_ = s; sample_mask_ = mask;
    if (factor) memcpy(blend_factor_, factor, 16); else { for (float& f : blend_factor_) f = 1.0f; }
    dirty_ |= D_BLEND;
}
void Context::set_depth(DepthState* s, uint32_t ref) { depth_ = s; stencil_ref_ = ref; dirty_ |= D_DEPTH; }
void Context::set_raster(RasterState* s) {
    if (raster_ != s) {
        bool clip_changed = !raster_ || !s || raster_->desc.DepthClipEnable != s->desc.DepthClipEnable;
        raster_ = s;
        dirty_ |= D_RASTER | D_SCISSOR | (clip_changed ? D_PIPELINE : 0);
    }
}
void Context::set_viewport(const d3d::VIEWPORT& v) { viewport_ = v; viewport_set_ = true; dirty_ |= D_VIEWPORT; }
void Context::set_scissor(const d3d::RECT& r) { scissor_ = r; scissor_set_ = true; dirty_ |= D_SCISSOR; }

void Context::set_targets(uint32_t count, View* const* rtvs, View* dsv) {
    ++srv_epoch_;
    count = std::min(count, MAX_RT);
    View* next[MAX_RT] = {};
    for (uint32_t i = 0; i < count; ++i) next[i] = rtvs ? rtvs[i] : nullptr;
    uint32_t used = 0;
    for (uint32_t i = 0; i < count; ++i) if (next[i]) used = i + 1;
    bool same = dsv == dsv_ && used == rt_count_;
    for (uint32_t i = 0; same && i < used; ++i) same = next[i] == rtv_[i];
    if (same) return;
    end_pass(PE_TARGETS);
    for (uint32_t i = 0; i < MAX_RT; ++i) rtv_[i] = i < used ? next[i] : nullptr;
    rt_count_ = used;
    if (dsv_ != dsv) dirty_ |= D_DEPTH;
    dsv_ = dsv;
    /* A pass covers the common size of its targets: what it loads, clears and stores of a larger depth target is not all of it. */
    dsv_partial_ = false;
    for (uint32_t i = 0; dsv && i < used; ++i) dsv_partial_ |= rtv_[i] && (rtv_[i]->width < dsv->width || rtv_[i]->height < dsv->height);
    dirty_ |= D_PIPELINE | D_SCISSOR | D_VIEWPORT;
}

/* ------------------------------------------------------------------ transitions */
void Context::transition(Texture* t, const VkImageSubresourceRange& range, VkImageLayout layout, bool rebind) {
    realize_font(t, "transition"); // includes CopyResource/CopySubresourceRegion/readback
    if (is_depth_texture(t) && !writable_attachment_layout(layout)) {   /* a depth target leaves its passes */
        if (t->ds.memory != depth_lean::BOTH) lean_materialize(t);
        t->ds.known = 0;
        if (layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL && layout != VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) t->shader_read = true;
    }
    uint32_t mip_end = range.baseMipLevel + (range.levelCount == VK_REMAINING_MIP_LEVELS ? t->mips - range.baseMipLevel : range.levelCount);
    uint32_t layer_end = range.baseArrayLayer + (range.layerCount == VK_REMAINING_ARRAY_LAYERS ? t->layers - range.baseArrayLayer : range.layerCount);
    for (uint32_t layer = range.baseArrayLayer; layer < layer_end; ++layer)
        for (uint32_t mip = range.baseMipLevel; mip < mip_end; ++mip) {
            VkImageLayout& current = t->layouts[layer * t->mips + mip];
            if (current == layout && !rebind) continue;
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            VkPipelineStageFlags src, dst;
            layout_access(current, true, src, b.srcAccessMask);
            layout_access(layout, false, dst, b.dstAccessMask);
            b.oldLayout = current; b.newLayout = layout;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = t->image;
            b.subresourceRange = VkImageSubresourceRange{t->aspect, mip, 1, layer, 1};
            barriers.images.push_back(b);
            barriers.src |= src; barriers.dst |= dst;
            current = layout;
            layout_changed();
            if (!gpu.caps.defer_attachment_transitions && writable_attachment_layout(layout)) {
                if (std::find(attachment_layouts_.begin(), attachment_layouts_.end(), t) == attachment_layouts_.end())
                    attachment_layouts_.push_back(t);
            }
        }
}

void Context::transition_view(View* v, VkImageLayout layout) { transition(v->texture, v->range, layout); }

VkImageLayout Context::srv_layout(const View* v) const {
    if (!is_depth_texture(v->texture)) return VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    if (dsv_ && dsv_->texture == v->texture &&
        (!(v->range.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) || dsv_->read_only_depth) &&
        (!(v->range.aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) || dsv_->read_only_stencil))
        return depth_view_layout(*dsv_);
    return VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
}

/* Textures left in an attachment layout by earlier passes go to their sampling layout now, so
 * later draws never have to split a render pass to read them. */
void Context::sweep_attachments() {
    if (gpu.caps.defer_attachment_transitions) return;
    for (size_t i = 0; i < attachment_layouts_.size();) {
        Texture* t = attachment_layouts_[i];
        bool current = false;
        for (uint32_t r = 0; r < rt_count_; ++r) current |= rtv_[r] && rtv_[r]->texture == t;
        if (dsv_ && dsv_->texture == t) current = true;
        if (current) { ++i; continue; }
        if (lean_texture(t)) {   /* nothing has sampled it: no round trip through a read-only layout */
            attachment_layouts_.erase(attachment_layouts_.begin() + long(i));
            continue;
        }
        VkImageLayout target = is_depth_texture(t) ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        attachment_layouts_.erase(attachment_layouts_.begin() + long(i));
        for (uint32_t layer = 0; layer < t->layers; ++layer)
            for (uint32_t mip = 0; mip < t->mips; ++mip) {
                VkImageLayout l = t->layout(mip, layer);
                if (writable_attachment_layout(l))
                    transition(t, VkImageSubresourceRange{t->aspect, mip, 1, layer, 1}, target);
            }
    }
}

/* ------------------------------------------------------------------ render passes */
bool Context::lean_texture(const Texture* t) {
    return !gpu.caps.compat && is_depth_texture(t) && !t->shader_read && t->mips == 1 && t->layers == 1 && t->samples == 1;
}
bool Context::lean_view(const View* v) { return v && !v->read_only_depth && !v->read_only_stencil && lean_texture(v->texture); }
bool Context::lean_bound() const { return !dsv_partial_ && lean_view(dsv_); }

/* What the current depth-stencil state tests and writes in the bound managed target. */
void Context::lean_needs(uint8_t& tests, uint8_t& writes) const {
    tests = writes = 0;
    if (!depth_) { tests = writes = depth_lean::DEPTH; return; }   /* the D3D11 default state */
    const d3d::DEPTH_STENCIL_DESC& d = depth_->desc;
    if (d.DepthEnable) {
        if (d.DepthWriteMask) tests = writes = depth_lean::DEPTH;
        else if (!lean_enabled_ || !depth_lean::depth_passes(dsv_->texture->ds, d.DepthFunc)) tests = depth_lean::DEPTH;
    }
    if (d.StencilEnable && (dsv_->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT)) {
        const auto& f = d.FrontFace; const auto& b = d.BackFace;   /* 1 = KEEP */
        tests |= depth_lean::STENCIL;
        if (d.StencilWriteMask && (f.StencilFailOp != 1 || f.StencilDepthFailOp != 1 || f.StencilPassOp != 1 ||
                                   b.StencilFailOp != 1 || b.StencilDepthFailOp != 1 || b.StencilPassOp != 1))
            writes |= depth_lean::STENCIL;
    }
}

/* Something other than a pass reads the image (a copy): write the constant it stands for. */
void Context::lean_materialize(Texture* t) {
    uint8_t missing = depth_lean::BOTH & ~t->ds.memory;
    const VkClearDepthStencilValue value{t->ds.depth, t->ds.stencil};
    t->ds.memory = depth_lean::BOTH;
    VkImageSubresourceRange range{t->aspect, 0, 1, 0, 1};
    transition(t, range, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    cmd_ = gpu.cmd();
    barriers.flush(cmd_);
    range.aspectMask = ((missing & depth_lean::DEPTH ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (missing & depth_lean::STENCIL ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)) & t->aspect;
    if (range.aspectMask) vk.vkCmdClearDepthStencilImage(cmd_, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &range);
    use(t);
}

/* The clip-space triangles of the draw about to start a pass, when it is a plain copy or blur quad into its only target,
 * written without blending or tests (quad_cover.h).  Reads what the CPU
 * wrote into the buffers: current contents of dynamic ones, the kept first bytes of others. */
bool Context::quad_points(quad_cover::Point (&points)[6]) const {
    const Shader* vs = shader_[VS];
    const Shader* ps = shader_[PS];
    if (cover_draw_.count != 6 || !vs || !ps || (ps->hash != quad_cover::PS_BLUR && ps->hash != quad_cover::PS_COPY)) return false;
    if (vs->hash != quad_cover::VS_DIRECT && vs->hash != quad_cover::VS_MATRIX) return false;
    auto miss = [](const char* why) {
        static unsigned noted = 0;
        if (noted < 12 && ++noted) log("RDVK_LOAD_LEAN not provable: %s", why);
        return false;
    };
    if (shader_[HS] || shader_[DS] || shader_[GS] || rt_count_ != 1 || !rtv_[0] || dsv_ || sample_mask_ != 0xFFFFFFFFu || topology_ != 4) return miss("state");
    const View* target = rtv_[0];
    if (target->texture->samples != 1 || target->range.layerCount != 1) return miss("target");
    if (!raster_ || raster_->desc.CullMode != 1 || raster_->desc.FillMode != 3 || (raster_->desc.ScissorEnable && scissor_set_)) return miss("raster");
    if (blend_) {
        const d3d::RENDER_TARGET_BLEND_DESC& b = blend_->desc.RenderTarget[0];
        if (blend_->desc.AlphaToCoverageEnable || b.BlendEnable || (b.RenderTargetWriteMask & 15) != 15) return miss("blend");
    }
    if (!viewport_set_ || viewport_.TopLeftX != 0 || viewport_.TopLeftY != 0 || viewport_.Width != float(target->width) || viewport_.Height != float(target->height) ||
        viewport_.MinDepth != 0 || viewport_.MaxDepth != 1) return miss("viewport");
    auto contents = [](const Buffer* b, uint64_t at, uint64_t size) -> const uint8_t* {
        if (!b || at + size > b->desc.ByteWidth) return nullptr;
        if (b->dynamic) return b->mapped ? b->mapped + at : nullptr;
        return at + size <= b->head.size() ? b->head.data() + at : nullptr;
    };
    if (!layout_ || !ib_ || (ib_format_ != 57 && ib_format_ != 42)) return miss("input");
    const InputLayout::Attribute* position = nullptr;
    for (const auto& a : layout_->attributes) if (a.location == 0) position = &a;
    if (!position || position->binding >= MAX_VB || (position->format_dxgi != 16 && position->format_dxgi != 6 && position->format_dxgi != 2)) return miss("position format");
    for (const auto& b : layout_->bindings) if (b.binding == position->binding && b.instanced) return miss("instanced");
    const VertexBinding& vb = vb_[position->binding];
    const uint32_t index_size = ib_format_ == 42 ? 4 : 2, position_size = position->format_dxgi == 16 ? 8 : 12;
    const uint8_t* indices = contents(ib_, ib_offset_ + uint64_t(cover_draw_.first) * index_size, 6 * index_size);
    if (!indices) {
        char why[120];
        snprintf(why, sizeof(why), "index buffer usage=%u bind=0x%x bytes=%u kept=%zu offset=%u first=%u", ib_->desc.Usage, ib_->desc.BindFlags,
                 ib_->desc.ByteWidth, ib_->head.size(), ib_offset_, cover_draw_.first);
        return miss(why);
    }
    float matrix[16];
    if (vs->hash == quad_cover::VS_MATRIX) {
        const uint8_t* m = contents(stage_[VS].cb[2], 0, sizeof(matrix));
        if (!m) return miss("constants not visible");
        memcpy(matrix, m, sizeof(matrix));
    }
    for (uint32_t i = 0; i < 6; ++i) {
        uint32_t index = 0;
        memcpy(&index, indices + i * index_size, index_size);
        const int64_t vertex = int64_t(index) + cover_draw_.base;
        const uint8_t* data = vertex < 0 ? nullptr : contents(vb.buffer, vb.offset + uint64_t(vertex) * vb.stride + position->offset, position_size);
        if (!data) return miss(vb.buffer && !vb.buffer->dynamic ? "vertex buffer not visible" : "vertex range");
        float v[3] = {0, 0, 0};
        memcpy(v, data, position_size);
        if (vs->hash == quad_cover::VS_DIRECT) points[i] = {v[0], v[1]};
        else if (!quad_cover::transform(v, matrix, points[i])) return miss("depth or perspective");
    }
    return true;
}

/* Once per presented frame. */
void Context::lean_frame() {
    lean_hint_.swap(lean_next_);
    lean_next_.clear();
    lean_index_ = 0;
    if (frames % 30 == 0) {
        std::string value = property("debug.fp.rdvk_depth_lean");   /* 0 off, 2 without the NONE load op */
        lean_enabled_ = value != "0";
        lean_none_ = gpu.caps.load_store_none && value != "2";
        cover_enabled_ = property("debug.fp.rdvk_load_lean") != "0";
    }
    if (frames % 600 == 0) {
        log("RDVK_DEPTH_LEAN state=%s load_none=%d per frame: passes=%.1f full=%.1f restarts=%.2f", lean_enabled_ ? "on" : "off", int(lean_none_),
            double(lean_stats_[0]) / 600.0, double(lean_stats_[1]) / 600.0, double(lean_stats_[2]) / 600.0);
        for (uint64_t& n : lean_stats_) n = 0;
        log("RDVK_LOAD_LEAN state=%s per frame: passes=%.1f", cover_enabled_ ? "on" : "off", double(cover_stats_) / 600.0);
        cover_stats_ = 0;
    }
}

void Context::begin_pass() {
    cmd_ = gpu.cmd();
    sweep_attachments();
    depth_lean::Ops lean_ops{};
    lean_ = lean_bound();
    if (dsv_ && !lean_) {   /* a read-only view of such a target, or a pass over a part of it: ordinary loads and stores */
        if (dsv_->texture->ds.memory != depth_lean::BOTH) lean_materialize(dsv_->texture);
        dsv_->texture->ds.known = 0;
    }
    if (lean_) {
        if (!lean_restart_) lean_slot_ = lean_index_++;
        bool full = !lean_enabled_ || lean_restart_ || lean_full_ || (lean_slot_ < lean_hint_.size() && lean_hint_[lean_slot_]);
        lean_ops = depth_lean::begin(dsv_->texture->ds, lean_pass_, full, lean_none_);
        ++lean_stats_[0]; lean_stats_[1] += full; lean_stats_[2] += lean_restart_;
        lean_restart_ = lean_full_ = false;
        dirty_ |= D_DEPTH;
    }
    /* A subsequent pass still needs to see writes to an attachment it reuses in place. */
    bool rebind = gpu.caps.compat || gpu.caps.defer_attachment_transitions || gpu.caps.attachment_rebind;
    for (uint32_t i = 0; i < rt_count_; ++i)
        if (rtv_[i]) {
            transition(rtv_[i]->texture, rtv_[i]->range, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, rebind);
            use(rtv_[i]->texture);
        }
    if (dsv_) {
        VkImageLayout layout = depth_view_layout(*dsv_);
        /* A managed target never leaves its attachment layout: a pass that reads or writes it waits for the one before it here. */
        const bool reads = lean_ && (lean_ops.load[0] == depth_lean::Load::Load || lean_ops.load[1] == depth_lean::Load::Load);
        transition(dsv_->texture, dsv_->range, layout, lean_ ? lean_pass_.full || reads : rebind && writable_attachment_layout(layout));
        use(dsv_->texture);
    }
    barriers.flush(cmd_);
    quad_cover::Point points[6];
    covered_ = cover_enabled_ && cover_draw_.count && !clear_[0].color && !clear_[0].discard && quad_points(points) && quad_cover::covers(points);
    cover_stats_ += covered_;
    VkRenderingAttachmentInfo colors[MAX_RT];
    uint32_t width = UINT32_MAX, height = UINT32_MAX;
    for (uint32_t i = 0; i < rt_count_; ++i) {
        VkRenderingAttachmentInfo& a = colors[i];
        a = VkRenderingAttachmentInfo{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        if (!rtv_[i]) { a.imageView = VK_NULL_HANDLE; continue; }
        a.imageView = rtv_[i]->view;
        a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        a.loadOp = clear_[i].color ? VK_ATTACHMENT_LOAD_OP_CLEAR : clear_[i].discard || covered_ ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD;
        a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        a.clearValue = clear_[i].value;
        width = std::min(width, rtv_[i]->width); height = std::min(height, rtv_[i]->height);
    }
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    VkRenderingAttachmentInfo stencil{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    if (dsv_) {
        PendingClear& c = clear_[MAX_RT];
        depth.imageView = dsv_->view;
        depth.imageLayout = depth_view_layout(*dsv_);
        depth.loadOp = c.depth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depth.clearValue = c.value;
        stencil = depth;
        stencil.loadOp = c.stencil ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        if (lean_) {
            const depth_lean::Contents& contents = dsv_->texture->ds;
            auto load = [](depth_lean::Load op) {
                return op == depth_lean::Load::Clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : op == depth_lean::Load::Load ? VK_ATTACHMENT_LOAD_OP_LOAD :
                       op == depth_lean::Load::None ? VK_ATTACHMENT_LOAD_OP_NONE_EXT : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            };
            depth.loadOp = load(lean_ops.load[0]); stencil.loadOp = load(lean_ops.load[1]);
            depth.storeOp = stencil.storeOp = lean_ops.store == depth_lean::Store::Store ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_NONE;
            depth.clearValue.depthStencil = stencil.clearValue.depthStencil = {contents.depth, contents.stencil};
        }
        width = std::min(width, dsv_->width); height = std::min(height, dsv_->height);
    }
    if (width == UINT32_MAX) { width = uint32_t(std::max(1.0f, viewport_.Width)); height = uint32_t(std::max(1.0f, viewport_.Height)); }
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea = VkRect2D{{0, 0}, {width, height}};
    info.layerCount = 1;
    info.colorAttachmentCount = rt_count_;
    info.pColorAttachments = colors;
    bool stencil_aspect = dsv_ && (dsv_->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT);
    info.pDepthAttachment = dsv_ ? &depth : nullptr;
    info.pStencilAttachment = stencil_aspect ? &stencil : nullptr;
    if (gpu.trace_submissions()) {
        const Shader* ps = shader_[PS];
        log("RDVK_SUBMIT_PASS serial=%llu frame=%llu pass=%llu role=%u ps=%s %ux%u", (unsigned long long)gpu.serial(),
            (unsigned long long)frames + 1, (unsigned long long)passes + 1, ps ? unsigned(ps->role) : unsigned(ROLE_NONE),
            ps ? ps->name : "-", width, height);
    }
    if (tracing)
        log("RDVK_TRACE pass_begin #%llu rt0=%p cload=%d ds=%p:%s dload=%d sload=%d satt=%d dlayout=%d %ux%u", (unsigned long long)passes + 1,
            rt_count_ && rtv_[0] ? static_cast<void*>(rtv_[0]->texture) : nullptr, rt_count_ ? int(colors[0].loadOp) : -1,
            dsv_ ? static_cast<void*>(dsv_->texture) : nullptr,
            dsv_ && dsv_->read_only_depth ? "ro" : "rw", int(depth.loadOp), int(stencil.loadOp), int(info.pStencilAttachment != nullptr),
            int(depth.imageLayout), width, height);
    if (gpu.caps.compat) {
        GraphicsKey key;
        key.color_count = rt_count_;
        key.samples = dsv_ ? dsv_->texture->samples : 1;
        for (uint32_t i = 0; i < rt_count_; ++i) {
            key.color[i] = rtv_[i] ? rtv_[i]->format : VK_FORMAT_UNDEFINED;
            if (rtv_[i]) key.samples = rtv_[i]->texture->samples;
        }
        key.depth = dsv_ ? dsv_->format : VK_FORMAT_UNDEFINED; key.stencil = stencil_aspect;
        compat_begin_pass(cmd_, key, info);
    } else vk.vkCmdBeginRendering(cmd_, &info);
    for (PendingClear& c : clear_) c = PendingClear{};
    in_pass_ = true;
    if (gpu.caps.reset_dynamic_per_pass) {
        dyn = DynamicCache{};
        dirty_ |= D_VIEWPORT | D_SCISSOR | D_RASTER | D_DEPTH | D_BLEND | D_TOPOLOGY | D_VB;
    }
    for (Query* q : active_queries_) open_query(q);
    ++passes;
}

/* Ends the current pass.  Outside a pass, clears still folded into the load ops of the current
 * targets are carried out by an empty pass first: whatever comes next (other targets, a copy, a
 * dispatch, a readback, the present) must see them. */
/* ------------------------------------------------------------------ occlusion queries */
namespace {
constexpr uint32_t QUERY_POOL_SIZE = 1024;
std::vector<VkQueryPool> query_pools;
std::vector<uint32_t> free_slots;                    /* reset, ready to begin */
std::deque<std::pair<uint64_t, uint32_t>> retired_slots;   /* (serial of the last use, slot) */

int occlusion_mode() {   /* 0 real queries, 1 old stub (0 samples), 2 always visible */
    static const int mode = [] {
        std::string m = property("debug.fp.rdvk_occlusion");
        int v = m == "stub" ? 1 : m == "visible" ? 2 : 0;
        if (v == 0 && !gpu.caps.host_query_reset) v = 2;
        log("RDVK_OCCLUSION mode=%s", v == 0 ? "vulkan queries" : v == 1 ? "stub (0 samples)" : "always visible");
        return v;
    }();
    return mode;
}
bool is_occlusion(const Query* q) { return q->desc.Query == d3d::QUERY_OCCLUSION || q->desc.Query == d3d::QUERY_OCCLUSION_PREDICATE; }
VkQueryPool pool_of(uint32_t slot) { return query_pools[slot / QUERY_POOL_SIZE]; }

uint32_t take_slot() {
    uint64_t done = gpu.completed();
    while (!retired_slots.empty() && retired_slots.front().first <= done) {
        uint32_t s = retired_slots.front().second;
        retired_slots.pop_front();
        vk.vkResetQueryPool(gpu.device, pool_of(s), s % QUERY_POOL_SIZE, 1);
        free_slots.push_back(s);
    }
    if (free_slots.empty()) {
        VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        info.queryType = VK_QUERY_TYPE_OCCLUSION;
        info.queryCount = QUERY_POOL_SIZE;
        VkQueryPool pool = VK_NULL_HANDLE;
        if (vk.vkCreateQueryPool(gpu.device, &info, nullptr, &pool) != VK_SUCCESS) return UINT32_MAX;
        vk.vkResetQueryPool(gpu.device, pool, 0, QUERY_POOL_SIZE);
        uint32_t base = uint32_t(query_pools.size()) * QUERY_POOL_SIZE;
        query_pools.push_back(pool);
        renderer_query_pools.fetch_add(1, std::memory_order_relaxed);
        for (uint32_t i = QUERY_POOL_SIZE; i-- > 0;) free_slots.push_back(base + i);
        log("RDVK_QUERY_POOL occlusion pools=%zu", query_pools.size());
    }
    uint32_t s = free_slots.back();
    free_slots.pop_back();
    return s;
}
void retire(std::vector<uint32_t>& slots, uint64_t serial) {
    for (uint32_t s : slots) retired_slots.emplace_back(serial, s);
    slots.clear();
}
}  // namespace

void Context::trace_poll() {
    lean_frame();
    static std::string last = property("debug.fp.rdvk_trace");
    if (tracing && trace_left_ > 1) { --trace_left_; log("RDVK_TRACE frame=%llu", (unsigned long long)frames); }
    else if (tracing) { tracing = false; trace_left_ = 0; log("RDVK_TRACE end frame=%llu", (unsigned long long)frames); }
    if (Texture* t = dump_pending) {
        dump_pending = nullptr;
        uint32_t w = 0, h = 0, f = 0;
        uint8_t* rgba = nullptr;
        uint32_t hr = 0;
        if (t->dxgi == 10 && t->kind == Kind::Texture2D) {
            /* RGBA16F: staging copy, halves to 8-bit RGBA (clamped). */
            w = t->width; h = t->height; f = 10;
            d3d::TEXTURE2D_DESC desc{w, h, 1, 1, 10, {1, 0}, d3d::USAGE_STAGING, 0, d3d::CPU_ACCESS_READ, 0};
            Texture* staging = nullptr;
            hr = create_texture(2, &desc, nullptr, &staging);
            if (hr == d3d::HR_S_OK) {
                copy_resource(staging, t);
                d3d::MAPPED_SUBRESOURCE mapped{};
                hr = map(staging, 0, d3d::MAP_READ, 0, &mapped);
                if (hr == d3d::HR_S_OK) {
                    rgba = static_cast<uint8_t*>(malloc(size_t(w) * h * 4));
                    auto half = [](uint16_t v) {
                        uint32_t e = (v >> 10) & 31, m = v & 1023;
                        float x = e == 0 ? m / 16777216.0f : e == 31 ? 65504.0f : (1.0f + m / 1024.0f) * float(1u << e) / 32768.0f;
                        return (v & 0x8000) ? -x : x;
                    };
                    for (uint32_t y = 0; y < h; ++y) {
                        const uint16_t* row = reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch);
                        for (uint32_t x = 0; x < w * 4; ++x) {
                            float v = half(row[x]);
                            rgba[size_t(y) * w * 4 + x] = uint8_t(std::min(1.0f, std::max(0.0f, v)) * 255.0f + 0.5f);
                        }
                    }
                    unmap(staging, 0);
                }
                release(staging);
            }
        } else {
            hr = read_texture(guest_of(t), &w, &h, &f, &rgba);
        }
        size_t nonzero = 0, alpha = 0;
        if (rgba) {
            for (size_t i = 0; i < size_t(w) * h; ++i) { nonzero += (rgba[i * 4] | rgba[i * 4 + 1] | rgba[i * 4 + 2]) != 0; alpha += rgba[i * 4 + 3] != 0; }
            char path[512];
            snprintf(path, sizeof(path), "%s/rdvk-dump-%ux%u.rgba", host->files_dir, w, h);
            if (FILE* file = fopen(path, "wb")) { fwrite(rgba, 4, size_t(w) * h, file); fclose(file); }
            free(rgba);
        }
        log("RDVK_DUMP tex=%p %ux%u dxgi=%u hr=0x%x pixels_with_colour=%zu pixels_with_alpha=%zu", static_cast<void*>(t), w, h, f, hr, nonzero, alpha);
        release(t);
        if (t == capture_copy_) { release(capture_copy_); capture_copy_ = nullptr; }
    }
    frame_draw_ = 0;
    if (frames % 30 == 0) {
        std::string skip = property("debug.fp.rdvk_skip");
        unsigned long long a = 0, b = 0;
        if (skip.empty() || sscanf(skip.c_str(), "%llu-%llu", &a, &b) != 2) a = b = 0;
        if (a != skip_lo_ || b != skip_hi_) log("RDVK_SKIP draws %llu..%llu of each frame", a, b);
        skip_lo_ = a; skip_hi_ = b;
    }
    if (frames % 60) return;
    std::string now = property("debug.fp.rdvk_trace");
    if (now != last && !now.empty() && now != "0") { tracing = true; trace_left_ = uint32_t(std::max(1, atoi(now.c_str()))); log("RDVK_TRACE begin frame=%llu draws so far=%llu", (unsigned long long)frames + 1, (unsigned long long)draws); }
    last = now;
}

void Context::capture_after_draw() {
    static const long long want = property("debug.fp.rdvk_capture").empty() ? -1 : atoll(property("debug.fp.rdvk_capture").c_str());
    if (want < 0 || (long long)(frame_draw_ - 1) != want || capture_copy_ || !rt_count_ || !rtv_[0]) return;
    Texture* src = rtv_[0]->texture;
    d3d::TEXTURE2D_DESC desc{src->width, src->height, 1, 1, src->dxgi, {1, 0}, d3d::USAGE_DEFAULT, d3d::BIND_SHADER_RESOURCE, 0, 0};
    if (create_texture(2, &desc, nullptr, &capture_copy_) != d3d::HR_S_OK) { capture_copy_ = nullptr; return; }
    copy_resource(capture_copy_, src);   /* ends the pass; the next draw begins a new one with LOAD */
    dump_pending = capture_copy_;
    add_ref(capture_copy_);
    log("RDVK_CAPTURE rt0=%p dxgi=%u %ux%u after draw fi=%lld", static_cast<void*>(src), src->dxgi, src->width, src->height, want);
}

void Context::trace_draw(const char* kind, uint32_t count, uint32_t instances, bool skipped) {
    char line[1600];
    int at = 0;
    auto put = [&](const char* fmt, auto... a) {
        if (at < int(sizeof(line)) - 1) at += snprintf(line + at, sizeof(line) - size_t(at), fmt, a...);
    };
    put("RDVK_TRACE d=%llu fi=%llu %s n=%u inst=%u skip=%d pipe=%d pass=%llu", (unsigned long long)draws, (unsigned long long)frame_draw_ - 1, kind, count, instances, int(skipped),
        int(bound_pipeline_ != VK_NULL_HANDLE), (unsigned long long)passes);
    for (uint32_t i = 0; i < rt_count_ && i < MAX_RT; ++i)
        if (rtv_[i]) put(" rt%u=%p:%u:%ux%u", i, static_cast<void*>(rtv_[i]->texture), rtv_[i]->texture->dxgi, rtv_[i]->width, rtv_[i]->height);
    if (dsv_) put(" ds=%p:%u%s", static_cast<void*>(dsv_->texture), dsv_->texture->dxgi, dsv_->read_only_depth ? ":ro" : "");
    put(" vp=%.0f,%.0f,%.0f,%.0f", double(viewport_.TopLeftX), double(viewport_.TopLeftY), double(viewport_.Width), double(viewport_.Height));
    if (raster_ && raster_->desc.ScissorEnable) put(" sc=%d,%d,%d,%d", scissor_.left, scissor_.top, scissor_.right, scissor_.bottom);
    put(" vs=%s ps=%s", shader_[VS] ? shader_[VS]->name : "-", shader_[PS] ? shader_[PS]->name : "-");
    if (blend_) {
        const d3d::RENDER_TARGET_BLEND_DESC& b = blend_->desc.RenderTarget[0];
        put(" blend=%u:%u/%u:%u/%u:wm%x a2c=%u", b.BlendEnable, b.SrcBlend, b.DestBlend, b.SrcBlendAlpha, b.DestBlendAlpha, b.RenderTargetWriteMask,
            blend_->desc.AlphaToCoverageEnable);
    }
    if (depth_) {
        const d3d::DEPTH_STENCIL_DESC& z = depth_->desc;
        put(" depth=%u/%u/%u stencil=%u:%u:ref%u ops=%u%u%u%u/%u%u%u%u masks=%02x/%02x", z.DepthEnable, z.DepthWriteMask, z.DepthFunc, z.StencilEnable,
            z.FrontFace.StencilFunc, stencil_ref_, z.FrontFace.StencilFailOp, z.FrontFace.StencilDepthFailOp, z.FrontFace.StencilPassOp,
            z.FrontFace.StencilFunc, z.BackFace.StencilFailOp, z.BackFace.StencilDepthFailOp, z.BackFace.StencilPassOp, z.BackFace.StencilFunc,
            z.StencilReadMask, z.StencilWriteMask);
    }
    if (raster_) put(" cull=%u", raster_->desc.CullMode);
    if (Shader* ps = shader_[PS]) {
        for (const Shader::BindingInfo& b : ps->bindings) {
            if (b.space == 0 && b.slot < MAX_CB) {
                Buffer* cb = stage_[PS].cb[b.slot];
                put(" cb%u=%u/%u", b.slot, cb ? cb->desc.ByteWidth : 0u, b.slot < 16 ? ps->cb_vec4[b.slot] * 16u : 0u);
            } else if (b.space == 2 && b.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && b.slot < MAX_SRV) {
                View* v = stage_[PS].srv[b.slot];
                if (!v || !v->texture) { put(" t%u=null", b.slot); continue; }
                Texture* t = v->texture;
                static const std::string dump = property("debug.fp.rdvk_dump");
                char size[32], slot_size[40];
                snprintf(size, sizeof(size), "%ux%u", t->width, t->height);
                snprintf(slot_size, sizeof(slot_size), "t%u:%u:%ux%u", b.slot, t->dxgi, t->width, t->height);
                if (!dump_pending && (dump == size || dump == slot_size)) { dump_pending = t; add_ref(t); }
                put(" t%u=%p:%u:%ux%u:m%u:l%u:u%u:b%x:v%d/%d", b.slot, static_cast<void*>(t), v->dxgi, t->width, t->height, t->mips, t->layers,
                    t->usage, t->bind, int(v->view_type), int(b.view));
            }
        }
    }
    log("%s", line);
}

void Context::open_query(Query* q) {
    uint32_t s = take_slot();
    if (s == UINT32_MAX) return;
    q->slots.push_back(s);
    q->open = true;
    vk.vkCmdBeginQuery(cmd_, pool_of(s), s % QUERY_POOL_SIZE, gpu.caps.occlusion_precise ? VK_QUERY_CONTROL_PRECISE_BIT : 0);
}

void Context::close_query(Query* q) {
    if (!q->open) return;
    uint32_t s = q->slots.back();
    vk.vkCmdEndQuery(cmd_, pool_of(s), s % QUERY_POOL_SIZE);
    q->open = false;
}

void Context::query_begin(Query* q) {
    ++query_stats[0];
    q->issued = false;
    q->serial = gpu.serial();
    if (!is_occlusion(q) || occlusion_mode() != 0) return;
    if (q->running) query_end(q);   /* Begin twice: the interval restarts */
    retire(q->slots, q->end_serial);
    q->running = true;
    active_queries_.push_back(q);
    if (in_pass_) open_query(q);
}

void Context::query_end(Query* q) {
    ++query_stats[1];
    q->serial = gpu.serial();
    q->issued = true;
    if (!q->running) return;
    close_query(q);
    q->running = false;
    q->end_serial = gpu.serial();
    active_queries_.erase(std::remove(active_queries_.begin(), active_queries_.end(), q), active_queries_.end());
}

int Context::query_samples(Query* q, uint64_t* samples) {
    ++query_stats[2];
    *samples = 0;
    if (!q->issued) { ++query_stats[4]; return 0; }
    if (q->serial >= gpu.serial()) flush();
    gpu.poll();
    if (gpu.completed() < q->serial) { ++query_stats[4]; return 0; }
    int mode = occlusion_mode();
    if (mode == 2) *samples = 1u << 20;
    if (mode == 0) {
        for (uint32_t s : q->slots) {
            uint64_t v = 0;
            VkResult r = vk.vkGetQueryPoolResults(gpu.device, pool_of(s), s % QUERY_POOL_SIZE, 1, sizeof(v), &v, sizeof(v), VK_QUERY_RESULT_64_BIT);
            if (r == VK_NOT_READY) { ++query_stats[4]; return 0; }
            *samples += v;
        }
    }
    ++query_stats[3];
    if (*samples) ++query_stats[5];
    return 1;
}

void Context::query_forget(Query* q) {
    if (q->running) {
        close_query(q);
        q->running = false;
        active_queries_.erase(std::remove(active_queries_.begin(), active_queries_.end(), q), active_queries_.end());
    }
    retire(q->slots, gpu.serial());
}

void Context::end_pass(uint8_t why) {
    if (in_pass_) ++pass_ends[why < PE_COUNT ? why : PE_OTHER];
    if (!in_pass_) {
        bool pending = false;
        for (const PendingClear& c : clear_) pending |= c.color || c.depth || c.stencil;
        if (!pending) { for (PendingClear& c : clear_) c.discard = false; return; }
        begin_pass();
    }
    for (Query* q : active_queries_) close_query(q);
    if (gpu.caps.compat) vk.vkCmdEndRenderPass(cmd_);
    else vk.vkCmdEndRendering(cmd_);
    in_pass_ = false;
    if (lean_) {
        depth_lean::end(dsv_->texture->ds, lean_pass_);
        if (lean_next_.size() <= lean_slot_) lean_next_.resize(lean_slot_ + 1);
        lean_next_[lean_slot_] |= lean_pass_.needed;
        lean_ = false;
    }
}

void Context::clear_rtv(View* v, const float color[4]) {
    memory_checkpoint(true);
    if (!v) return;
    if (city_watch_) city_cleared(v->texture);
    if (tracing)
        log("RDVK_TRACE clear_rtv tex=%p dxgi=%u current=%d in_pass=%d color=%g,%g,%g,%g", static_cast<void*>(v->texture), v->texture->dxgi,
            int(std::any_of(rtv_, rtv_ + rt_count_, [&](View* r) { return r == v; })), int(in_pass_), double(color[0]), double(color[1]),
            double(color[2]), double(color[3]));
    for (uint32_t i = 0; i < rt_count_; ++i) {
        if (rtv_[i] != v) continue;
        if (!in_pass_) {   /* folded into the load op of the coming pass */
            clear_[i].color = true;
            memcpy(clear_[i].value.color.float32, color, 16);
            return;
        }
        VkClearAttachment a{VK_IMAGE_ASPECT_COLOR_BIT, i, {}};
        memcpy(a.clearValue.color.float32, color, 16);
        VkClearRect rect{{{0, 0}, {v->width, v->height}}, 0, 1};
        vk.vkCmdClearAttachments(cmd_, 1, &a, 1, &rect);
        return;
    }
    /* Not a current target: clear the image outside of a pass. */
    end_pass(PE_CLEAR_RTV);
    cmd_ = gpu.cmd();
    transition_view(v, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    barriers.flush(cmd_);
    VkClearColorValue value;
    memcpy(value.float32, color, 16);
    vk.vkCmdClearColorImage(cmd_, v->texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &v->range);
    use(v->texture);
}

void Context::clear_dsv(View* v, uint32_t flags, float depth, uint8_t stencil) {
    memory_checkpoint(true);
    if (!v || !(flags & 3)) return;
    bool clear_depth = (flags & 1) && !v->read_only_depth;
    bool clear_stencil = (flags & 2) && !v->read_only_stencil && (v->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT);
    if (!clear_depth && !clear_stencil) return;
    if (tracing)
        log("RDVK_TRACE clear_dsv view=%p tex=%p current=%d in_pass=%d depth=%d(%g) stencil=%d(%u)", static_cast<void*>(v), static_cast<void*>(v->texture),
            int(v == dsv_), int(in_pass_), int(clear_depth), double(depth), int(clear_stencil), unsigned(stencil));
    const uint8_t aspects = uint8_t((clear_depth ? depth_lean::DEPTH : 0) | (clear_stencil ? depth_lean::STENCIL : 0));
    if (lean_view(v)) {   /* outside of a pass a clear is only noted */
        const bool inside = in_pass_ && lean_ && v == dsv_;
        if (in_pass_ && !inside && dsv_ && dsv_->texture == v->texture) end_pass(PE_CLEAR_DSV);
        depth_lean::clear(v->texture->ds, inside ? &lean_pass_ : nullptr, aspects, depth, stencil);
        if (!inside) return;
        dirty_ |= D_DEPTH;
    }
    if (v == dsv_ && !dsv_partial_) {
        if (!in_pass_) {
            PendingClear& c = clear_[MAX_RT];
            if (clear_depth) { c.depth = true; c.value.depthStencil.depth = depth; }
            if (clear_stencil) { c.stencil = true; c.value.depthStencil.stencil = stencil; }
            /* A pending clear of one aspect keeps the other's value. */
            return;
        }
        VkClearAttachment a{VkImageAspectFlags((clear_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (clear_stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)), 0, {}};
        a.clearValue.depthStencil = {depth, stencil};
        VkClearRect rect{{{0, 0}, {v->width, v->height}}, 0, 1};
        if (a.aspectMask) vk.vkCmdClearAttachments(cmd_, 1, &a, 1, &rect);
        return;
    }
    end_pass(PE_CLEAR_DSV);
    cmd_ = gpu.cmd();
    transition_view(v, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    barriers.flush(cmd_);
    VkClearDepthStencilValue value{depth, stencil};
    VkImageSubresourceRange range = v->range;
    range.aspectMask = (clear_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (clear_stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
    vk.vkCmdClearDepthStencilImage(cmd_, v->texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &range);
    use(v->texture);
}

void Context::clear_uav(View* v, const uint32_t values[4], bool floats) {
    memory_checkpoint(true);
    if (!v) return;
    end_pass(PE_CLEAR_UAV);
    cmd_ = gpu.cmd();
    if (v->texture) {
        transition_view(v, VK_IMAGE_LAYOUT_GENERAL);
        barriers.flush(cmd_);
        VkClearColorValue value;
        memcpy(floats ? (void*)value.float32 : (void*)value.uint32, values, 16);
        vk.vkCmdClearColorImage(cmd_, v->texture->image, VK_IMAGE_LAYOUT_GENERAL, &value, 1, &v->range);
        use(v->texture);
    } else if (v->buffer) {
        Buffer* b = v->buffer;
        vk.vkCmdFillBuffer(cmd_, b->buffer, b->offset + v->buffer_offset, v->buffer_size & ~VkDeviceSize(3), values[0]);
        barriers.src |= VK_PIPELINE_STAGE_TRANSFER_BIT; barriers.dst |= SHADERS;
        barriers.memory_src |= VK_ACCESS_TRANSFER_WRITE_BIT; barriers.memory_dst |= VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        use(b);
    }
}

/* ------------------------------------------------------------------ descriptors */
void Context::bind_descriptors(VkPipelineBindPoint point, const PipelineLayout* layout, const Shader* const* shaders, uint32_t count) {
    (void)shaders; (void)count;
    if (layout->entries.empty()) return;
    VkWriteDescriptorSet writes[64];
    VkDescriptorBufferInfo buffers[64];
    VkDescriptorImageInfo images[64];
    VkBufferView texels[64];
    uint32_t n = 0;
    bool reset = pushed_layout != layout || pushed_point != point || !layout->push;
    if (reset) { pushed_layout = layout; pushed_point = point; for (PushedEntry& p : pushed) p = PushedEntry{}; }
    size_t limit = std::min<size_t>(layout->entries.size(), 64);
    for (size_t i = 0; i < limit; ++i) {
        const LayoutEntry& e = layout->entries[i];
        VkWriteDescriptorSet& w = writes[n];
        w = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstBinding = e.binding; w.descriptorCount = 1; w.descriptorType = e.type;
        PushedEntry value{};
        const StageBindings& sb = stage_[e.stage];
        switch (e.space) {
        case 0: {  /* constant buffer */
            VkDescriptorBufferInfo& bi = buffers[n];
            if (e.icb) bi = VkDescriptorBufferInfo{e.icb->uniform, 0, VkDeviceSize((e.icb->uniform_data.size() + 15) & ~size_t(15))};
            else if (Buffer* b = e.slot < MAX_CB ? sb.cb[e.slot] : nullptr) {
                bi = VkDescriptorBufferInfo{b->buffer, b->offset, std::min<VkDeviceSize>(b->desc.ByteWidth, 65536)};
                use(b);
            } else bi = VkDescriptorBufferInfo{dummy_buffer, 0, 65536};
            w.pBufferInfo = &bi;
            value = PushedEntry{uint64_t(bi.buffer), bi.offset, bi.range};
            break;
        }
        case 1: {  /* sampler */
            VkDescriptorImageInfo& ii = images[n];
            Sampler* s = e.slot < MAX_SAMPLER ? sb.sampler[e.slot] : nullptr;
            ii = VkDescriptorImageInfo{s ? s->sampler : default_sampler_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
            w.pImageInfo = &ii;
            value = PushedEntry{uint64_t(ii.sampler), 0, 0};
            break;
        }
        case 2: case 3: {  /* SRV / UAV */
            View* v = e.space == 2 ? (e.slot < MAX_SRV ? sb.srv[e.slot] : nullptr) : (e.slot < MAX_UAV ? uav_[e.slot] : nullptr);
            if (e.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || e.type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
                VkDescriptorImageInfo& ii = images[n];
                ensure_font_view(v);
                VkImageView typed = v && v->texture && v->view ? view_of_type(v, e.view) : VK_NULL_HANDLE;
                if (v && v->texture && v->texture->font_owner && !v->texture->font_drawn) {
                    auto* t = v->texture; t->font_drawn = true;
                    log("RDVK_FONT_DRAW tex=%p owner=%llx page=%u frame=%llu compute=%d", (void*)t,
                        (unsigned long long)t->font_owner, t->font_page, (unsigned long long)frames,
                        int(point == VK_PIPELINE_BIND_POINT_COMPUTE));
                }
                bool ok = typed != VK_NULL_HANDLE;
                VkImageView none = ok ? VK_NULL_HANDLE : dummy_view(e.view);
                ii = VkDescriptorImageInfo{VK_NULL_HANDLE, ok ? typed : none,
                                           ok ? (e.space == 3 ? VK_IMAGE_LAYOUT_GENERAL : v->texture->layout(v->range.baseMipLevel, v->range.baseArrayLayer))
                                              : none ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED};
                if (ok) use(v->texture);
                w.pImageInfo = &ii;
                value = PushedEntry{uint64_t(ii.imageView), uint64_t(ii.imageLayout), 0};
            } else if (e.type == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER || e.type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER) {
                texels[n] = v && v->texel ? v->texel : dummy_texel();
                if (v && v->buffer) use(v->buffer);
                w.pTexelBufferView = &texels[n];
                value = PushedEntry{uint64_t(texels[n]), 0, 0};
            } else {  /* raw / structured buffer */
                VkDescriptorBufferInfo& bi = buffers[n];
                if (v && v->buffer) {
                    Buffer* b = v->buffer;
                    bi = VkDescriptorBufferInfo{b->buffer, b->offset + v->buffer_offset, v->buffer_size};
                    use(b);
                } else bi = VkDescriptorBufferInfo{dummy_buffer, 0, 65536};
                w.pBufferInfo = &bi;
                value = PushedEntry{uint64_t(bi.buffer), bi.offset, bi.range};
            }
            break;
        }
        default: {  /* UAV counters: not used by the engine */
            VkDescriptorBufferInfo& bi = buffers[n];
            bi = VkDescriptorBufferInfo{dummy_buffer, 0, 256};
            w.pBufferInfo = &bi;
            value = PushedEntry{uint64_t(dummy_buffer), 0, 256};
            break;
        }
        }
        if (!reset && pushed[i].a == value.a && pushed[i].b == value.b && pushed[i].c == value.c) continue;
        pushed[i] = value;
        ++n;
    }
    if (!n) return;
    if (layout->push) {
        vk.vkCmdPushDescriptorSetKHR(cmd_, point, layout->layout, 0, n, writes);
    } else {
        VkDescriptorSet set = allocate_set(layout->set_layout);
        for (uint32_t i = 0; i < n; ++i) writes[i].dstSet = set;
        vk.vkUpdateDescriptorSets(gpu.device, n, writes, 0, nullptr);
        vk.vkCmdBindDescriptorSets(cmd_, point, layout->layout, 0, 1, &set, 0, nullptr);
    }
}

/* ------------------------------------------------------------------ draws */
void Context::prepare_draw() {
    memory_checkpoint(true);
    cmd_ = gpu.cmd();
    Shader* const graphics[5] = {shader_[VS], shader_[HS], shader_[DS], shader_[GS], shader_[PS]};
    /* Shader resources reach their sampling layout before the pass (or split it). */
    uint64_t layouts_now = g_layout_epoch.load(std::memory_order_relaxed);
    bool check_srv = !srv_clean_ || srv_epoch_ != srv_checked_epoch_ || layouts_now != layouts_checked_epoch_;
    bool srv_clean = true;
    for (uint32_t s = 0; check_srv && s < 5; ++s) {
        if (!graphics[s]) continue;
        const StageBindings& sb = stage_[s];
        for (const Shader::BindingInfo& b : graphics[s]->bindings) {
            if (b.space != 2 || b.type != VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || b.slot >= MAX_SRV) continue;
            View* v = sb.srv[b.slot];
            if (!v || !v->texture) continue;
            VkImageLayout want = srv_layout(v);
            if (srv_layout_matches(*v, want)) continue;
            if (in_pass_) {
                static unsigned noted = 0;
                if (noted < 24 && ++noted)
                    log("RDVK_SPLIT_CAUSE stage=%u slot=%u tex=%p dxgi=%u %ux%u mips=%u layers=%u bind=0x%x layout=%d want=%d is_rt=%d is_ds=%d ps=%s",
                        s, b.slot, static_cast<void*>(v->texture), v->texture->dxgi, v->texture->width, v->texture->height, v->texture->mips,
                        v->texture->layers, v->texture->bind, int(v->texture->layout(v->range.baseMipLevel, v->range.baseArrayLayer)), int(want),
                        int(std::any_of(rtv_, rtv_ + rt_count_, [&](View* r) { return r && r->texture == v->texture; })),
                        int(dsv_ && dsv_->texture == v->texture), shader_[PS] ? shader_[PS]->name : "-");
                end_pass(PE_SPLIT);
                dirty_ |= D_ALL;
            }
            transition_view(v, want);
        }
    }
    if (check_srv) { srv_clean_ = srv_clean; srv_checked_epoch_ = srv_epoch_; layouts_checked_epoch_ = g_layout_epoch.load(std::memory_order_relaxed); }
    if (lean_bound()) {
        uint8_t tests, writes;
        lean_needs(tests, writes);
        const bool first = !in_pass_;
        if (first) { lean_full_ = tests || writes; begin_pass(); }
        if (!depth_lean::draw(dsv_->texture->ds, lean_pass_, tests, writes)) {
            end_pass(PE_SPLIT);
            dirty_ |= D_ALL;
            lean_restart_ = true;
            begin_pass();
            depth_lean::draw(dsv_->texture->ds, lean_pass_, tests, writes);
        } else if (!first) barriers.flush(cmd_);
    } else if (!in_pass_) begin_pass();
    else barriers.flush(cmd_);

    uint32_t klass = 2, points = 0;
    VkPrimitiveTopology topology = vk_topology(topology_, &klass, &points);
    if ((dirty_ & D_LAYOUT) || !graphics_layout_) { graphics_layout_ = layout_for(graphics, 5, false); dirty_ &= ~D_LAYOUT; }
    const PipelineLayout* layout = graphics_layout_;
    if (gpu.caps.compat && (dirty_ & (D_RASTER | D_DEPTH | D_VB))) dirty_ |= D_PIPELINE;
    if (dirty_ & (D_PIPELINE | D_TOPOLOGY)) {
        GraphicsKey key;
        for (int i = 0; i < 5; ++i) key.shader[i] = graphics[i];
        key.input = layout_ ? layout_->key : 0;
        key.blend = blend_ ? blend_->key : 0;
        key.color_count = rt_count_;
        for (uint32_t i = 0; i < rt_count_; ++i) key.color[i] = rtv_[i] ? rtv_[i]->format : VK_FORMAT_UNDEFINED;
        key.depth = dsv_ ? dsv_->format : VK_FORMAT_UNDEFINED;
        key.stencil = dsv_ && (dsv_->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT);
        key.samples = rt_count_ && rtv_[0] ? rtv_[0]->texture->samples : dsv_ ? dsv_->texture->samples : 1;
        key.topology_class = shader_[HS] ? 3 : klass;
        key.patch_points = points;
        key.sample_mask = sample_mask_;
        key.depth_clamp = 1;
        key.depth_clip = raster_ ? raster_->desc.DepthClipEnable : 1;
        if (gpu.caps.compat) {
            key.compat_profile = 1; key.compat_topology = topology;
            const auto* r = raster_ ? &raster_->desc : nullptr;
            key.compat_cull = !r ? VK_CULL_MODE_BACK_BIT : r->CullMode == 1 ? VK_CULL_MODE_NONE :
                r->CullMode == 2 ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT;
            key.compat_front = r && r->FrontCounterClockwise ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
            key.compat_bias = r && (r->DepthBias || r->SlopeScaledDepthBias != 0);
            d3d::DEPTH_STENCIL_DESC def{1, 1, 2, 0, 0xFF, 0xFF, {}, {1, 1, 1, 8}, {1, 1, 1, 8}};
            const auto& d = depth_ ? depth_->desc : def;
            key.compat_depth_test = dsv_ && d.DepthEnable;
            key.compat_depth_write = dsv_ && d.DepthEnable && d.DepthWriteMask && !dsv_->read_only_depth;
            key.compat_depth_op = compare_of(d.DepthFunc);
            key.compat_stencil = dsv_ && d.StencilEnable && key.stencil;
            if (atoi(property("debug.fp.rdvk_debug").c_str()) & 1) key.compat_stencil = 0;
            const d3d::DEPTH_STENCILOP_DESC* faces[] = {&d.FrontFace, &d.BackFace};
            for (uint32_t i = 0; i < 2; ++i) {
                key.compat_stencil_ops[i * 4] = stencil_op(faces[i]->StencilFailOp);
                key.compat_stencil_ops[i * 4 + 1] = stencil_op(faces[i]->StencilPassOp);
                key.compat_stencil_ops[i * 4 + 2] = stencil_op(faces[i]->StencilDepthFailOp);
                key.compat_stencil_ops[i * 4 + 3] = compare_of(faces[i]->StencilFunc);
            }
            for (uint32_t i = 0; i < MAX_VB; ++i) key.compat_stride[i] = vb_[i].buffer ? vb_[i].stride : 0;
            for (uint32_t i = 0; i < rt_count_; ++i) if (rtv_[i]) key.samples = rtv_[i]->texture->samples;
        }
        VkPipeline pipeline = last_key_valid_ && key == last_key_ ? last_pipeline_ : graphics_pipeline(key, layout, layout_, blend_);
        last_key_ = key; last_pipeline_ = pipeline; last_key_valid_ = true;
        if (pipeline != bound_pipeline_) {
            if (pipeline) vk.vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            bound_pipeline_ = pipeline;
            if (pipeline) {
                uint32_t samples = key.samples;
                vk.vkCmdPushConstants(cmd_, layout->layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &samples);
            }
        }
        dirty_ &= ~D_PIPELINE;
    }
    if (dirty_ & D_TOPOLOGY) {
        if (dyn.topology != topology) { if (!gpu.caps.compat) vk.vkCmdSetPrimitiveTopology(cmd_, topology); dyn.topology = topology; }
        dirty_ &= ~D_TOPOLOGY;
    }
    if (dirty_ & D_VIEWPORT) {
        VkViewport vp{viewport_.TopLeftX, viewport_.TopLeftY + viewport_.Height, viewport_.Width, -viewport_.Height,
                      std::clamp(viewport_.MinDepth, 0.0f, 1.0f), std::clamp(viewport_.MaxDepth, 0.0f, 1.0f)};
        if (!viewport_set_ || viewport_.Width <= 0) {
            uint32_t w = rt_count_ && rtv_[0] ? rtv_[0]->width : dsv_ ? dsv_->width : 1;
            uint32_t h = rt_count_ && rtv_[0] ? rtv_[0]->height : dsv_ ? dsv_->height : 1;
            vp = VkViewport{0, float(h), float(w), -float(h), 0, 1};
        }
        if (!dyn.viewport_valid || memcmp(&vp, &dyn.viewport, sizeof(vp))) {
            if (gpu.caps.compat) vk.vkCmdSetViewport(cmd_, 0, 1, &vp); else vk.vkCmdSetViewportWithCount(cmd_, 1, &vp);
            dyn.viewport = vp; dyn.viewport_valid = true;
        }
        dirty_ &= ~D_VIEWPORT;
    }
    if (dirty_ & D_SCISSOR) {
        VkRect2D sc;
        if (raster_ && raster_->desc.ScissorEnable && scissor_set_) {
            int32_t x = std::max(0, scissor_.left), y = std::max(0, scissor_.top);
            sc = VkRect2D{{x, y}, {uint32_t(std::max(0, scissor_.right - x)), uint32_t(std::max(0, scissor_.bottom - y))}};
        } else sc = VkRect2D{{0, 0}, {16384, 16384}};
        if (!dyn.scissor_valid || memcmp(&sc, &dyn.scissor, sizeof(sc))) {
            if (gpu.caps.compat) vk.vkCmdSetScissor(cmd_, 0, 1, &sc); else vk.vkCmdSetScissorWithCount(cmd_, 1, &sc);
            dyn.scissor = sc; dyn.scissor_valid = true;
        }
        dirty_ &= ~D_SCISSOR;
    }
    if (dirty_ & D_RASTER) {
        const d3d::RASTERIZER_DESC* r = raster_ ? &raster_->desc : nullptr;
        VkCullModeFlags cull = !r ? VK_CULL_MODE_BACK_BIT : r->CullMode == 1 ? VK_CULL_MODE_NONE : r->CullMode == 2 ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT;
        VkFrontFace front = r && r->FrontCounterClockwise ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
        if (cull != dyn.cull) { if (!gpu.caps.compat) vk.vkCmdSetCullMode(cmd_, cull); dyn.cull = cull; }
        if (front != dyn.front) { if (!gpu.caps.compat) vk.vkCmdSetFrontFace(cmd_, front); dyn.front = front; }
        float bias[3] = {r ? float(r->DepthBias) : 0.0f, r ? r->DepthBiasClamp : 0.0f, r ? r->SlopeScaledDepthBias : 0.0f};
        if (bias[1] != 0.0f && !gpu.caps.depth_bias_clamp) {
            /* depthBiasClamp is an optional feature (external-theories T02 h): unclamped bias. */
            if (first_time("depth_bias_clamp")) log("RDVK_FALLBACK depthBiasClamp unsupported: DepthBiasClamp %g ignored", double(bias[1]));
            bias[1] = 0.0f;
        }
        VkBool32 enable = bias[0] != 0.0f || bias[2] != 0.0f;
        if (enable != dyn.bias_enable) { if (!gpu.caps.compat) vk.vkCmdSetDepthBiasEnable(cmd_, enable); dyn.bias_enable = enable; }
        if (memcmp(bias, dyn.bias, sizeof(bias))) { vk.vkCmdSetDepthBias(cmd_, bias[0], bias[1], bias[2]); memcpy(dyn.bias, bias, sizeof(bias)); }
        dirty_ &= ~D_RASTER;
    }
    if (dirty_ & D_DEPTH) {
        d3d::DEPTH_STENCIL_DESC def{1, 1, 2, 0, 0xFF, 0xFF, {}, {1, 1, 1, 8}, {1, 1, 1, 8}};
        const d3d::DEPTH_STENCIL_DESC& d = depth_ ? depth_->desc : def;
        VkBool32 test = dsv_ ? d.DepthEnable : VK_FALSE;
        VkBool32 write = dsv_ && d.DepthEnable && d.DepthWriteMask && !dsv_->read_only_depth;
        if (test && !write && lean_ && lean_enabled_ && depth_lean::depth_passes(dsv_->texture->ds, d.DepthFunc)) test = VK_FALSE;
        VkCompareOp op = compare_of(d.DepthFunc);
        VkBool32 stencil = dsv_ && d.StencilEnable && (dsv_->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT);
        static const int debug_flags = atoi(property("debug.fp.rdvk_debug").c_str());
        if (debug_flags & 1) stencil = VK_FALSE;   /* diagnostics: debug.fp.rdvk_debug=1, no stencil test */
        if (test != dyn.depth_test) { if (!gpu.caps.compat) vk.vkCmdSetDepthTestEnable(cmd_, test); dyn.depth_test = test; }
        if (write != dyn.depth_write) { if (!gpu.caps.compat) vk.vkCmdSetDepthWriteEnable(cmd_, write); dyn.depth_write = write; }
        if (op != dyn.depth_op) { if (!gpu.caps.compat) vk.vkCmdSetDepthCompareOp(cmd_, op); dyn.depth_op = op; }
        if (stencil != dyn.stencil_test) { if (!gpu.caps.compat) vk.vkCmdSetStencilTestEnable(cmd_, stencil); dyn.stencil_test = stencil; }
        uint32_t hash = d.FrontFace.StencilFailOp | d.FrontFace.StencilDepthFailOp << 4 | d.FrontFace.StencilPassOp << 8 | d.FrontFace.StencilFunc << 12 |
                        d.BackFace.StencilFailOp << 16 | d.BackFace.StencilDepthFailOp << 20 | d.BackFace.StencilPassOp << 24 | d.BackFace.StencilFunc << 28;
        uint32_t stencil_write_mask = dsv_ && dsv_->read_only_stencil ? 0u : d.StencilWriteMask;
        uint32_t masks = d.StencilReadMask | stencil_write_mask << 8;
        if (hash != dyn.stencil_hash || masks != (dyn.stencil_ref >> 8 & 0xFFFF) || stencil_ref_ != (dyn.stencil_ref & 0xFF)) {
            if (!gpu.caps.compat) vk.vkCmdSetStencilOp(cmd_, VK_STENCIL_FACE_FRONT_BIT, stencil_op(d.FrontFace.StencilFailOp), stencil_op(d.FrontFace.StencilPassOp),
                                 stencil_op(d.FrontFace.StencilDepthFailOp), compare_of(d.FrontFace.StencilFunc));
            if (!gpu.caps.compat) vk.vkCmdSetStencilOp(cmd_, VK_STENCIL_FACE_BACK_BIT, stencil_op(d.BackFace.StencilFailOp), stencil_op(d.BackFace.StencilPassOp),
                                 stencil_op(d.BackFace.StencilDepthFailOp), compare_of(d.BackFace.StencilFunc));
            vk.vkCmdSetStencilCompareMask(cmd_, VK_STENCIL_FACE_FRONT_AND_BACK, d.StencilReadMask);
            vk.vkCmdSetStencilWriteMask(cmd_, VK_STENCIL_FACE_FRONT_AND_BACK, stencil_write_mask);
            vk.vkCmdSetStencilReference(cmd_, VK_STENCIL_FACE_FRONT_AND_BACK, stencil_ref_ & 0xFF);
            dyn.stencil_hash = hash; dyn.stencil_ref = (stencil_ref_ & 0xFF) | masks << 8;
        }
        dirty_ &= ~D_DEPTH;
    }
    if (dirty_ & D_BLEND) {
        if (memcmp(blend_factor_, dyn.blend, 16)) { vk.vkCmdSetBlendConstants(cmd_, blend_factor_); memcpy(dyn.blend, blend_factor_, 16); }
        dirty_ &= ~D_BLEND;
    }
    if (dirty_ & D_VB) {
        VkBuffer buffers[MAX_VB]; VkDeviceSize offsets[MAX_VB], strides[MAX_VB];
        uint32_t count = 0;
        for (uint32_t i = 0; i < MAX_VB; ++i) if (vb_[i].buffer) count = i + 1;
        if (layout_) for (const auto& b : layout_->bindings) count = std::max(count, b.binding + 1);
        count = std::min(count, MAX_VB);
        for (uint32_t i = 0; i < count; ++i) {
            if (Buffer* b = vb_[i].buffer) { buffers[i] = b->buffer; offsets[i] = b->offset + vb_[i].offset; strides[i] = vb_[i].stride; use(b); }
            else { buffers[i] = dummy_buffer; offsets[i] = 0; strides[i] = 0; }
        }
        if (count && (count != dyn.vb_count || memcmp(buffers, dyn.vb_buffer, count * sizeof(VkBuffer)) ||
                      memcmp(offsets, dyn.vb_offset, count * sizeof(VkDeviceSize)) || memcmp(strides, dyn.vb_stride, count * sizeof(VkDeviceSize)))) {
            if (gpu.caps.compat) vk.vkCmdBindVertexBuffers(cmd_, 0, count, buffers, offsets);
            else vk.vkCmdBindVertexBuffers2(cmd_, 0, count, buffers, offsets, nullptr, strides);
            dyn.vb_count = count;
            memcpy(dyn.vb_buffer, buffers, count * sizeof(VkBuffer));
            memcpy(dyn.vb_offset, offsets, count * sizeof(VkDeviceSize));
            memcpy(dyn.vb_stride, strides, count * sizeof(VkDeviceSize));
        }
        dirty_ &= ~D_VB;
    }
    if (dirty_ & D_IB) {
        if (ib_) {
            VkDeviceSize offset = ib_->offset + ib_offset_;
            VkIndexType type = ib_format_ == 42 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
            if (ib_->buffer != dyn.ib_buffer || offset != dyn.ib_offset || type != dyn.ib_type) {
                vk.vkCmdBindIndexBuffer(cmd_, ib_->buffer, offset, type);
                dyn.ib_buffer = ib_->buffer; dyn.ib_offset = offset; dyn.ib_type = type;
            }
            use(ib_);
        }
        dirty_ &= ~D_IB;
    }
    bind_descriptors(VK_PIPELINE_BIND_POINT_GRAPHICS, layout, graphics, 5);
    dirty_ &= ~D_DESCRIPTORS;
}

void Context::draw(uint32_t count, uint32_t first) {
    if (!count || !shader_[VS]) return;
    if (skip_draw()) return;
    if (fp_skip_draw()) { if (tracing) trace_draw("draw", count, 1, true); return; }
    if (city_watch_) city_before_draw();
    prepare_draw();
    if (tracing) trace_draw("draw", count, 1, false);
    if(burst_trace_requested)burst_trace_stages(shader_[VS]?shader_[VS]->name:nullptr,shader_[HS]?shader_[HS]->name:nullptr,
        shader_[DS]?shader_[DS]->name:nullptr,shader_[GS]?shader_[GS]->name:nullptr,shader_[PS]?shader_[PS]->name:nullptr);
    if (bound_pipeline_) vk.vkCmdDraw(cmd_, count, 1, first, 0);
    ++draws;
    if (fp_lowres_) fp_finish_lowres();
}

void Context::draw_indexed(uint32_t count, uint32_t first, int32_t base, uint32_t instances) {
    if (!count || !instances || !shader_[VS] || !ib_) return;
    if (skip_draw()) return;
    if (fp_skip_draw()) { if (tracing) trace_draw("indexed", count, instances, true); return; }
    if (city_watch_) city_before_draw();
    if (geometry::drawing.load(std::memory_order_relaxed)) count = geometry::draw(count, first, base);
    cover_draw_ = {count, first, base};
    covered_ = false;
    prepare_draw();
    cover_draw_ = {};
    if (covered_ && !bound_pipeline_) {   /* no pipeline, no draw: the target must not keep undefined contents */
        VkClearAttachment none{VK_IMAGE_ASPECT_COLOR_BIT, 0, {}};
        VkClearRect all{{{0, 0}, {rtv_[0]->width, rtv_[0]->height}}, 0, 1};
        vk.vkCmdClearAttachments(cmd_, 1, &none, 1, &all);
    }
    if (tracing) trace_draw("indexed", count, instances, false);
    if(burst_trace_requested)burst_trace_stages(shader_[VS]?shader_[VS]->name:nullptr,shader_[HS]?shader_[HS]->name:nullptr,
        shader_[DS]?shader_[DS]->name:nullptr,shader_[GS]?shader_[GS]->name:nullptr,shader_[PS]?shader_[PS]->name:nullptr);
    if (bound_pipeline_) vk.vkCmdDrawIndexed(cmd_, count, instances, first, base, 0);
    if (tracing) capture_after_draw();
    ++draws;
    if (fp_lowres_) fp_finish_lowres();
}

void Context::dispatch(uint32_t x, uint32_t y, uint32_t z) {
    memory_checkpoint(true);
    Shader* cs = shader_[CS];
    if(burst_trace_requested)burst_trace_compute(cs?cs->name:nullptr);
    if (!cs || !x || !y || !z) return;
    if (tracing) log("RDVK_TRACE dispatch %ux%ux%u cs=%s", x, y, z, cs->name);
    fp_clamp_dispatch(x, y);
    end_pass(PE_DISPATCH);
    cmd_ = gpu.cmd();
    const StageBindings& sb = stage_[CS];
    for (const Shader::BindingInfo& b : cs->bindings) {
        if (b.space == 2 && b.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && b.slot < MAX_SRV && sb.srv[b.slot] && sb.srv[b.slot]->texture)
            transition_view(sb.srv[b.slot], srv_layout(sb.srv[b.slot]));
        if (b.space == 3 && b.type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE && b.slot < MAX_UAV && uav_[b.slot] && uav_[b.slot]->texture)
            transition_view(uav_[b.slot], VK_IMAGE_LAYOUT_GENERAL);
    }
    barriers.flush(cmd_);
    const Shader* shaders[1] = {cs};
    const PipelineLayout* layout = layout_for(shaders, 1, true);
    VkPipeline pipeline = compute_pipeline(cs, layout);
    if (!pipeline) return;
    vk.vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    bind_descriptors(VK_PIPELINE_BIND_POINT_COMPUTE, layout, shaders, 1);
    if (gpu.trace_submissions())
        log("RDVK_SUBMIT_DISPATCH serial=%llu frame=%llu cs=%s %ux%ux%u", (unsigned long long)gpu.serial(),
            (unsigned long long)frames + 1, cs->name, x, y, z);
    vk.vkCmdDispatch(cmd_, x, y, z);
    /* D3D11 orders every dispatch before later reads and writes of its outputs. */
    VkMemoryBarrier mem{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mem.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    mem.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_INDIRECT_COMMAND_READ_BIT |
                        VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT;
    vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mem, 0, nullptr, 0, nullptr);
    /* Graphics state is unaffected, but descriptors pushed for compute replaced the graphics ones. */
    pushed_layout = nullptr;
    dirty_ |= D_DESCRIPTORS;
}

/* ------------------------------------------------------------------ buffers and maps */
/* A dynamic buffer of more than 1 MiB (the engine's user vertex/index buffers: 40 MiB, discarded
 * when they wrap) gets an allocation of its own for every DISCARD instead of a stream chunk of that
 * size; the old one is freed once the GPU used it. */
bool Context::discard_home(Buffer* b) {
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = (b->desc.ByteWidth + 15) & ~VkDeviceSize(15);
    info.usage = gpu.stream.usage();
    VkBuffer home = VK_NULL_HANDLE;
    if (vk.vkCreateBuffer(gpu.device, &info, nullptr, &home) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vk.vkGetBufferMemoryRequirements(gpu.device, home, &req);
    Allocation memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0, false, MemoryKind::Buffer);
    if (!memory.memory || !memory.mapped || vk.vkBindBufferMemory(gpu.device, home, memory.memory, memory.offset) != VK_SUCCESS) {
        vk.vkDestroyBuffer(gpu.device, home, nullptr);
        if (memory.memory) gpu.memory.release(memory);
        return false;
    }
    gpu.stream.release(b->chunk, gpu.serial());
    release_home(b);
    b->home = home; b->home_memory = memory;
    b->buffer = home; b->offset = 0; b->mapped = memory.mapped; b->chunk = -1;
    ++b->discards;
    dirty_ |= D_DESCRIPTORS | D_VB | D_IB;
    return true;
}

uint8_t* Context::discard(Buffer* b, uint32_t bytes) {
    if (b->desc.ByteWidth > (1u << 20) && discard_home(b)) return b->mapped;
    Slice s = gpu.stream.allocate((std::max<uint32_t>(bytes, b->desc.ByteWidth) + 15) & ~uint32_t(15));
    gpu.stream.retain(s.chunk);
    gpu.stream.release(b->chunk, gpu.serial());
    if (b->home) release_home(b);
    ++b->discards;
    b->buffer = s.buffer; b->offset = s.offset; b->mapped = s.data; b->chunk = s.chunk;
    dirty_ |= D_DESCRIPTORS | D_VB | D_IB;
    return s.data;
}

/* Dynamic buffers whose contents outlived their stream chunk (mapped once, drawn for many frames)
 * keep the whole 8 MiB chunk from being reused.  Their contents move to an allocation of their own
 * (exact size, host visible) until the next DISCARD gives them a stream slice again; the chunk is
 * free once the frames recorded so far completed.  Runs at present, on the render thread. */
void Context::compact_stream() {
    std::vector<int32_t> pinned;
    gpu.stream.pinned(gpu.completed(), pinned);
    if (pinned.empty()) return;
    std::sort(pinned.begin(), pinned.end());
    uint32_t moved = 0;
    uint64_t bytes = 0;
    VkBufferUsageFlags usage = gpu.stream.usage();
    for_each_dynamic_buffer([&](Buffer* b) {
        if (b->chunk < 0 || !std::binary_search(pinned.begin(), pinned.end(), b->chunk)) return;
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = (b->desc.ByteWidth + 15) & ~VkDeviceSize(15);
        info.usage = usage;
        VkBuffer home = VK_NULL_HANDLE;
        if (vk.vkCreateBuffer(gpu.device, &info, nullptr, &home) != VK_SUCCESS) return;
        VkMemoryRequirements req;
        vk.vkGetBufferMemoryRequirements(gpu.device, home, &req);
        Allocation memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0, false, MemoryKind::Buffer);
        if (!memory.memory || !memory.mapped || vk.vkBindBufferMemory(gpu.device, home, memory.memory, memory.offset) != VK_SUCCESS) {
            vk.vkDestroyBuffer(gpu.device, home, nullptr);
            if (memory.memory) gpu.memory.release(memory);
            return;
        }
        memcpy(memory.mapped, b->mapped, b->desc.ByteWidth);   /* Allocation::mapped already points at the allocation */
        gpu.stream.release(b->chunk, gpu.serial());
        b->home = home; b->home_memory = memory;
        b->buffer = home; b->offset = 0; b->mapped = memory.mapped; b->chunk = -1;
        ++moved; bytes += info.size;
    });
    if (moved) dirty_ |= D_DESCRIPTORS | D_VB | D_IB;
    home_buffers_ += moved;
    home_bytes_ += bytes;
}

uint32_t Context::map(Resource* r, uint32_t sub, uint32_t type, uint32_t flags, d3d::MAPPED_SUBRESOURCE* out) {
    /* D3D11_MAP_FLAG_DO_NOT_WAIT is not honoured: the game passes MapFlags 0 at all ten of its Map call
     * sites (IDA, 2026-11-21) and the native hooks pass 0.  A nonzero value is counted (RDVK_SYNC
     * map_flags) and logged once; the Map then waits as with 0. */
    if (flags) {
        ++gpu.sync.map_flags;
        if (first_time("map_flags")) log("RDVK_MAP_FLAGS type=%u flags=0x%x (waits as with 0)", type, flags);
    }
    if (r->kind == Kind::Buffer) {
        auto* b = static_cast<Buffer*>(r);
        if (b->dynamic) {
            if (type == d3d::MAP_WRITE_DISCARD) discard(b, b->desc.ByteWidth);
            out->pData = reinterpret_cast<uint64_t>(b->mapped);
            out->RowPitch = out->DepthPitch = b->desc.ByteWidth;
            return d3d::HR_S_OK;
        }
        if (b->staging) {
            if (type != d3d::MAP_WRITE) wait_for(b);
            out->pData = reinterpret_cast<uint64_t>(b->mapped);
            out->RowPitch = out->DepthPitch = b->desc.ByteWidth;
            return d3d::HR_S_OK;
        }
        return d3d::HR_E_INVALIDARG;
    }
    auto* t = static_cast<Texture*>(r);
    if (sub >= t->mips * t->layers) return d3d::HR_E_INVALIDARG;
    if (t->readback && type == d3d::MAP_READ && sub == 0 && t->readback->issued) {
        ReadbackRing& ring = *t->readback;
        uint32_t index = ring.issued >= READBACK_RING ? ring.next : (ring.next + READBACK_RING - 1) % READBACK_RING;
        return map(ring.ring[index], 0, type, flags, out);
    }
    const Format& f = format(t->dxgi);
    uint32_t mip = sub % t->mips;
    if (t->usage == d3d::USAGE_STAGING) {
        if (type != d3d::MAP_WRITE && type != d3d::MAP_WRITE_DISCARD) wait_for(t);
        out->pData = reinterpret_cast<uint64_t>(t->linear_memory.mapped + t->sub_offset[sub]);
        out->RowPitch = t->sub_pitch[sub];
        out->DepthPitch = t->sub_pitch[sub] * row_count(f, t->sub_height(mip));
        if (tracing && type == d3d::MAP_READ) {
            const uint8_t* p = reinterpret_cast<const uint8_t*>(out->pData);
            size_t n = out->DepthPitch, nz = 0;
            for (size_t i = 0; i < n; ++i) nz += p[i] != 0;
            log("RDVK_TRACE map_read tex=%p dxgi=%u %ux%u sub=%u bytes=%zu nonzero=%zu", static_cast<void*>(t), t->dxgi, t->width, t->height, sub, n, nz);
        }
        return d3d::HR_S_OK;
    }
    if (t->usage == d3d::USAGE_DYNAMIC) {
        /* A dynamic texture: the CPU writes a stream slice, Unmap copies it into the image. */
        uint32_t pitch = row_bytes(f, t->sub_width(mip));
        VkDeviceSize bytes = VkDeviceSize(pitch) * row_count(f, t->sub_height(mip)) * t->sub_depth(mip);
        Slice s = gpu.stream.allocate(bytes, 16);
        gpu.stream.retain(s.chunk);
        if (t->sub_offset.size() != size_t(t->mips) * t->layers) { t->sub_offset.assign(size_t(t->mips) * t->layers, 0); t->sub_pitch.assign(size_t(t->mips) * t->layers, 0); }
        t->sub_offset[sub] = s.offset;
        t->sub_pitch[sub] = pitch;
        t->linear = s.buffer;
        t->linear_memory.mapped = s.data - s.offset;
        t->linear_memory.block = s.chunk;  /* the retained chunk */
        out->pData = reinterpret_cast<uint64_t>(s.data);
        out->RowPitch = pitch;
        out->DepthPitch = pitch * row_count(f, t->sub_height(mip));
        return d3d::HR_S_OK;
    }
    return d3d::HR_E_INVALIDARG;
}

void Context::unmap(Resource* r, uint32_t sub) {
    if (r->kind != Kind::Buffer) {
        auto* t = static_cast<Texture*>(r);
        if (t->usage == d3d::USAGE_DYNAMIC && t->linear) {
            end_pass(PE_UNMAP);
            cmd_ = gpu.cmd();
            uint32_t mip = sub % t->mips, layer = sub / t->mips;
            transition(t, VkImageSubresourceRange{t->aspect, mip, 1, layer, 1}, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            barriers.flush(cmd_);
            const Format& f = format(t->dxgi);
            VkBufferImageCopy copy{};
            copy.bufferOffset = t->sub_offset[sub];
            copy.bufferRowLength = t->sub_pitch[sub] / f.bytes * f.block;
            copy.imageSubresource = VkImageSubresourceLayers{t->aspect, mip, layer, 1};
            copy.imageExtent = VkExtent3D{t->sub_width(mip), t->sub_height(mip), t->sub_depth(mip)};
            vk.vkCmdCopyBufferToImage(cmd_, t->linear, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            transition(t, VkImageSubresourceRange{t->aspect, mip, 1, layer, 1}, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            gpu.stream.release(t->linear_memory.block, gpu.serial());
            t->linear = VK_NULL_HANDLE;
            use(t);
        }
    }
}

void Context::upload_buffer(Buffer* b, uint32_t offset, const void* data, uint32_t bytes, bool in_stream) {
    if (in_stream) {
        end_pass(PE_UPDATE_BUFFER);
        cmd_ = gpu.cmd();
        barriers.flush(cmd_);
        Slice s = gpu.stream.allocate(bytes, 16);
        memcpy(s.data, data, bytes);
        VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        before.srcAccessMask = VK_ACCESS_MEMORY_READ_BIT;
        before.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &before, 0, nullptr, 0, nullptr);
        VkBufferCopy copy{s.offset, b->offset + offset, bytes};
        vk.vkCmdCopyBuffer(cmd_, s.buffer, b->buffer, 1, &copy);
        VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        after.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        after.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
        vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &after, 0, nullptr, 0, nullptr);
        use(b);
        return;
    }
    auto lock = gpu.upload_lock();
    gpu.upload_reserve(bytes);
    Slice s = gpu.staging.allocate(bytes, 16);
    memcpy(s.data, data, bytes);
    gpu.upload_copy(s.buffer, b->buffer, VkBufferCopy{s.offset, b->offset + offset, bytes});
}

namespace {
/* Large initial textures must not leave a second scene's worth of pixels in the upload ring
 * until Present resumes. Submit bounded row strips from private command resources instead.
 * Only new, not-yet-published images use this path: no recorded draw or upload can reference
 * the image yet. Queue access is externally synchronized with the submission/present worker. */
bool upload_texture_bounded(Texture* t, const d3d::SUBRESOURCE_DATA* data, VkDeviceSize total) {
    static const VkDeviceSize budget = [] {
        std::string value = property("debug.fp.rdvk_upload_mb");
        unsigned long mb = value.empty() ? (gpu.caps.vendor == 0x13b5 ? 16ul : 0ul) : strtoul(value.c_str(), nullptr, 0);
        return VkDeviceSize(std::min(mb, 256ul)) << 20;
    }();
    if (!budget || total < budget || t->aspect != VK_IMAGE_ASPECT_COLOR_BIT) return false;
    const Format& f = format(t->dxgi);
    // At least one full block-row fits, even for an unusually wide texture.
    VkDeviceSize capacity = std::max<VkDeviceSize>(budget, row_bytes(f, t->width));
    auto upload_lock = gpu.upload_lock();
    VkBuffer buffer = VK_NULL_HANDLE;
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = capacity; bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    vk_check(vk.vkCreateBuffer(gpu.device, &bi, nullptr, &buffer), "vkCreateBuffer(bounded upload)");
    VkMemoryRequirements req{}; vk.vkGetBufferMemoryRequirements(gpu.device, buffer, &req);
    Allocation memory = gpu.memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        0, true, MemoryKind::Upload);
    vk_check(vk.vkBindBufferMemory(gpu.device, buffer, memory.memory, memory.offset), "vkBindBufferMemory(bounded upload)");
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; pi.queueFamilyIndex = gpu.family;
    vk_check(vk.vkCreateCommandPool(gpu.device, &pi, nullptr, &pool), "vkCreateCommandPool(bounded upload)");
    VkCommandBuffer command = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool; ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ai.commandBufferCount = 1;
    vk_check(vk.vkAllocateCommandBuffers(gpu.device, &ai, &command), "vkAllocateCommandBuffers(bounded upload)");
    VkFence fence = VK_NULL_HANDLE;
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    vk_check(vk.vkCreateFence(gpu.device, &fi, nullptr, &fence), "vkCreateFence(bounded upload)");
    auto begin = [&] {
        vk_check(vk.vkResetCommandPool(gpu.device, pool, 0), "vkResetCommandPool(bounded upload)");
        vk_check(vk.vkResetFences(gpu.device, 1, &fence), "vkResetFences(bounded upload)");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk_check(vk.vkBeginCommandBuffer(command, &begin), "vkBeginCommandBuffer(bounded upload)");
    };
    auto finish = [&] {
        vk_check(vk.vkEndCommandBuffer(command), "vkEndCommandBuffer(bounded upload)");
        gpu.upload_immediate(command, fence);  // fence completes before reusing the buffer or pool
    };
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.image = t->image; barrier.subresourceRange = {t->aspect, 0, t->mips, 0, t->layers};
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    begin();
    vk.vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    finish();
    uint32_t strips = 0;
    for (uint32_t i = 0; i < t->mips * t->layers; ++i) {
        if (!data[i].pSysMem) continue;
        uint32_t mip = i % t->mips, layer = i / t->mips;
        uint32_t pitch = row_bytes(f, t->sub_width(mip)), rows = row_count(f, t->sub_height(mip));
        uint32_t src_pitch = data[i].SysMemPitch ? data[i].SysMemPitch : pitch;
        size_t src_slice = data[i].SysMemSlicePitch ? data[i].SysMemSlicePitch : size_t(src_pitch) * rows;
        uint32_t batch = uint32_t(std::max<VkDeviceSize>(1, capacity / pitch));
        const uint8_t* src = reinterpret_cast<const uint8_t*>(data[i].pSysMem);
        for (uint32_t z = 0; z < t->sub_depth(mip); ++z) {
            for (uint32_t row = 0; row < rows;) {
                uint32_t n = std::min(batch, rows - row);
                for (uint32_t r = 0; r < n; ++r)
                    memcpy(memory.mapped + size_t(r) * pitch, src + size_t(z) * src_slice + size_t(row + r) * src_pitch, pitch);
                VkBufferImageCopy copy{};
                copy.imageSubresource = {t->aspect, mip, layer, 1};
                copy.imageOffset = {0, int32_t(row * f.block), int32_t(z)};
                copy.imageExtent = {t->sub_width(mip), std::min(n * f.block, t->sub_height(mip) - row * f.block), 1};
                begin();
                vk.vkCmdCopyBufferToImage(command, buffer, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
                finish(); ++strips; row += n;
            }
        }
    }
    VkImageLayout final_layout = t->aspect != VK_IMAGE_ASPECT_COLOR_BIT ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    t->shader_read = is_depth_texture(t);
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; barrier.newLayout = final_layout;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    begin();
    vk.vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    finish();
    vk.vkDestroyFence(gpu.device, fence, nullptr);
    vk.vkDestroyCommandPool(gpu.device, pool, nullptr);
    vk.vkDestroyBuffer(gpu.device, buffer, nullptr); gpu.memory.release(memory);
    std::fill(t->layouts.begin(), t->layouts.end(), final_layout); layout_changed();
    if (memory_stats_enabled())
        log("RDVK_BOUNDED_UPLOAD image=%llx total_kb=%llu scratch_kb=%llu strips=%u", (unsigned long long)(uintptr_t)t->image,
            (unsigned long long)(total >> 10), (unsigned long long)(capacity >> 10), strips);
    return true;
}
}  // namespace

void Context::upload_texture_initial(Texture* t, const d3d::SUBRESOURCE_DATA* data) {
    if (t->font_owner) log("RDVK_FONT_UPLOAD tex=%p owner=%llx page=%u sub=0 box=0,0,0:%u,%u,1 kind=initial_or_realize frame=%llu",
        (void*)t, (unsigned long long)t->font_owner, t->font_page, t->width, t->height,
        (unsigned long long)font_log_frame.load(std::memory_order_relaxed));
    const Format& f = format(t->dxgi);
    uint32_t count = t->mips * t->layers;
    VkDeviceSize total = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t mip = i % t->mips;
        total += VkDeviceSize(row_bytes(f, t->sub_width(mip))) * row_count(f, t->sub_height(mip)) * t->sub_depth(mip);
        total = (total + 15) & ~VkDeviceSize(15);
    }
    if (upload_texture_bounded(t, data, total)) return;
    auto lock = gpu.upload_lock();
    gpu.upload_reserve(total);
    Slice s = gpu.staging.allocate(total, 16);
    std::vector<VkBufferImageCopy> copies;
    VkDeviceSize at = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t mip = i % t->mips, layer = i / t->mips;
        uint32_t pitch = row_bytes(f, t->sub_width(mip)), rows = row_count(f, t->sub_height(mip)), slices = t->sub_depth(mip);
        const uint8_t* src = reinterpret_cast<const uint8_t*>(data[i].pSysMem);
        if (src) {
            uint32_t src_pitch = data[i].SysMemPitch ? data[i].SysMemPitch : pitch;
            uint32_t src_slice = data[i].SysMemSlicePitch ? data[i].SysMemSlicePitch : src_pitch * rows;
            for (uint32_t z = 0; z < slices; ++z)
                for (uint32_t y = 0; y < rows; ++y)
                    memcpy(s.data + at + (size_t(z) * rows + y) * pitch, src + size_t(z) * src_slice + size_t(y) * src_pitch, pitch);
            VkBufferImageCopy c{};
            c.bufferOffset = s.offset + at;
            c.imageSubresource = VkImageSubresourceLayers{t->aspect, mip, layer, 1};
            c.imageExtent = VkExtent3D{t->sub_width(mip), t->sub_height(mip), slices};
            copies.push_back(c);
        }
        at += VkDeviceSize(pitch) * rows * slices;
        at = (at + 15) & ~VkDeviceSize(15);
    }
    /* Recorded by the render thread at the next submit (Gpu::upload). */
    VkImage image = t->image;
    VkBuffer source = s.buffer;
    VkImageSubresourceRange whole{t->aspect, 0, t->mips, 0, t->layers};
    VkImageLayout final_layout = t->aspect != VK_IMAGE_ASPECT_COLOR_BIT ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    t->shader_read = is_depth_texture(t);
    gpu.upload([image, source, whole, final_layout, copies = std::move(copies)](VkCommandBuffer cmd) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = whole;
        vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        if (!copies.empty()) vk.vkCmdCopyBufferToImage(cmd, source, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(copies.size()), copies.data());
        b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = final_layout;
        b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    }, total);
    std::fill(t->layouts.begin(), t->layouts.end(), final_layout);
    layout_changed();
}

void Context::update_subresource(Resource* r, uint32_t sub, const d3d::BOX* box, const void* data, uint32_t row_pitch, uint32_t depth_pitch) {
    if(gpu.recording_thread())memory_checkpoint(true);
    if (!data) return;
    if (r->kind == Kind::Buffer) {
        auto* b = static_cast<Buffer*>(r);
        uint32_t offset = box ? box->left : 0, bytes = box ? box->right - box->left : b->desc.ByteWidth;
        if (!bytes) return;
        geometry::written(b);
        if (b->dynamic || b->staging) { memcpy(b->mapped + offset, data, bytes); return; }
        b->keep_head(offset, static_cast<const uint8_t*>(data), bytes);
        upload_buffer(b, offset, data, bytes, b->last_use >= gpu.serial());
        return;
    }
    auto* t = static_cast<Texture*>(r);
    if (sub >= t->mips * t->layers) return;
    if (store_font_upload(t, sub, box, data, row_pitch)) return;
    std::vector<uint8_t> scaled;
    d3d::BOX scaled_box;
    if (t->shrink) {
        /* Interface art made smaller at creation (ui_texture_shrink.h): an update is in the engine's
         * coordinates of the full picture, so it is filtered down the same way and clipped. */
        uint32_t s = t->shrink, x0 = box ? box->left : 0, y0 = box ? box->top : 0;
        unsigned w0 = box ? box->right - box->left : t->source_width, h0 = box ? box->bottom - box->top : t->source_height;
        if (!w0 || !h0 || box && box->front + 1 != box->back && box->back) return;
        unsigned w = w0, h = h0;
        fp_ui_texture::shrink(static_cast<const uint8_t*>(data), row_pitch ? row_pitch : w0 * 4, w, h, 0, s, scaled);
        scaled_box = d3d::BOX{x0 >> s, y0 >> s, 0, std::min((x0 >> s) + w, t->width), std::min((y0 >> s) + h, t->height), 1};
        if (first_time("ui_texture_update"))
            log("RDVK_UI_TEXTURE_UPDATE %ux%u at %u,%u of a %ux%u texture shrunk %u times", w0, h0, x0, y0, t->width, t->height, s);
        if (scaled_box.left >= scaled_box.right || scaled_box.top >= scaled_box.bottom) return;
        box = &scaled_box; data = scaled.data(); row_pitch = w * 4; depth_pitch = 0;
    }
    const Format& f = format(t->dxgi);
    uint32_t mip = sub % t->mips, layer = sub / t->mips;
    uint32_t x = box ? box->left : 0, y = box ? box->top : 0, z = box ? box->front : 0;
    uint32_t w = box ? box->right - box->left : t->sub_width(mip), h = box ? box->bottom - box->top : t->sub_height(mip);
    uint32_t d = box ? box->back - box->front : t->sub_depth(mip);
    if (!w || !h || !d) return;
    if (t->usage == d3d::USAGE_STAGING) {
        uint32_t rows = row_count(f, h);
        for (uint32_t zz = 0; zz < d; ++zz)
            for (uint32_t yy = 0; yy < rows; ++yy)
                memcpy(t->linear_memory.mapped + t->sub_offset[sub] + (size_t(z + zz) * row_count(f, t->sub_height(mip)) + y / f.block + yy) * t->sub_pitch[sub] + x / f.block * f.bytes,
                       static_cast<const uint8_t*>(data) + size_t(zz) * depth_pitch + size_t(yy) * row_pitch, row_bytes(f, w));
        return;
    }
    uint32_t pitch = row_bytes(f, w), rows = row_count(f, h);
    VkDeviceSize bytes = VkDeviceSize(pitch) * rows * d;
    bool in_stream = t->last_use >= gpu.serial();
    std::unique_lock<std::mutex> lock;
    if (!in_stream) lock = gpu.upload_lock();
    if (!in_stream) gpu.upload_reserve(bytes);
    Slice s = in_stream ? gpu.stream.allocate(bytes, 16) : gpu.staging.allocate(bytes, 16);
    for (uint32_t zz = 0; zz < d; ++zz)
        for (uint32_t yy = 0; yy < rows; ++yy)
            memcpy(s.data + (size_t(zz) * rows + yy) * pitch, static_cast<const uint8_t*>(data) + size_t(zz) * depth_pitch + size_t(yy) * row_pitch, pitch);
    VkBufferImageCopy copy{};
    copy.bufferOffset = s.offset;
    copy.imageSubresource = VkImageSubresourceLayers{t->aspect, mip, layer, 1};
    copy.imageOffset = VkOffset3D{int32_t(x), int32_t(y), int32_t(z)};
    copy.imageExtent = VkExtent3D{w, h, d};
    VkImageSubresourceRange range{t->aspect, mip, 1, layer, 1};
    VkImageLayout final_layout = t->layout(mip, layer);
    if (final_layout == VK_IMAGE_LAYOUT_UNDEFINED || final_layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
        final_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    if (in_stream) {
        end_pass(PE_UPDATE_TEXTURE);
        cmd_ = gpu.cmd();
        transition(t, range, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        barriers.flush(cmd_);
        vk.vkCmdCopyBufferToImage(cmd_, s.buffer, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        transition(t, range, final_layout);
        use(t);
    } else {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.oldLayout = t->layout(mip, layer); b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b.srcAccessMask = 0; b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = t->image; b.subresourceRange = range;
        VkBuffer source = s.buffer;
        gpu.upload([b, copy, source, final_layout](VkCommandBuffer cmd) {
            VkImageMemoryBarrier x = b;
            vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &x);
            vk.vkCmdCopyBufferToImage(cmd, source, x.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            x.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; x.newLayout = final_layout;
            x.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; x.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &x);
        }, bytes);
        t->layouts[layer * t->mips + mip] = final_layout;
        layout_changed();
    }
}

void Context::copy_resource(Resource* dst, Resource* src) {
    memory_checkpoint(true);
    if (!dst || !src) return;
    if (tracing && dst->kind != Kind::Buffer && src->kind != Kind::Buffer) {
        auto* d = static_cast<Texture*>(dst); auto* s = static_cast<Texture*>(src);
        log("RDVK_TRACE copy dst=%p:%u:%ux%u:u%u src=%p:%u:%ux%u:u%u", static_cast<void*>(d), d->dxgi, d->width, d->height, d->usage,
            static_cast<void*>(s), s->dxgi, s->width, s->height, s->usage);
    }
    end_pass(PE_COPY);
    cmd_ = gpu.cmd();
    if (dst->kind == Kind::Buffer && src->kind == Kind::Buffer) {
        auto* d = static_cast<Buffer*>(dst); auto* s = static_cast<Buffer*>(src);
        geometry::written(d);
        d->head.clear();
        barriers.flush(cmd_);
        VkBufferCopy copy{s->offset, d->offset, std::min(d->desc.ByteWidth, s->desc.ByteWidth)};
        vk.vkCmdCopyBuffer(cmd_, s->buffer, d->buffer, 1, &copy);
        VkMemoryBarrier mem{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mem.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; mem.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_HOST_READ_BIT;
        vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mem, 0, nullptr, 0, nullptr);
        use(d); use(s);
        return;
    }
    auto* d = static_cast<Texture*>(dst); auto* s = static_cast<Texture*>(src);
    if (!d->readback_slot && d->kind == Kind::Texture2D && d->usage == d3d::USAGE_STAGING && (d->cpu & d3d::CPU_ACCESS_READ) &&
        d->width * d->height <= 16 && d->mips == 1 && d->layers == 1 && d->samples == 1 && s->kind == Kind::Texture2D) {
        if (!d->readback) {
            d->readback = new ReadbackRing();
            d3d::TEXTURE2D_DESC desc{d->width, d->height, 1, 1, d->dxgi, {1, 0}, d3d::USAGE_STAGING, 0, d3d::CPU_ACCESS_READ, 0};
            for (Texture*& slot : d->readback->ring) {
                if (create_texture(2, &desc, nullptr, &slot) != d3d::HR_S_OK) stop("readback ring allocation");
                slot->readback_slot = true;
            }
        }
        ReadbackRing& ring = *d->readback;
        copy_resource(ring.ring[ring.next], src);
        ring.next = (ring.next + 1) % READBACK_RING;
        ++ring.issued;
        return;
    }
    uint32_t mips = std::min(d->mips, s->mips), layers = std::min(d->layers, s->layers);
    if (s->usage == d3d::USAGE_STAGING) {
        wait_for(s);
        for (uint32_t layer = 0; layer < layers; ++layer)
            for (uint32_t mip = 0; mip < mips; ++mip) {
                uint32_t sub = layer * s->mips + mip;
                update_subresource(d, layer * d->mips + mip, nullptr,
                    s->linear_memory.mapped + s->sub_offset[sub], s->sub_pitch[sub],
                    s->sub_pitch[sub] * row_count(format(s->dxgi), s->sub_height(mip)));
            }
        return;
    }
    if (d->font_owner) log("RDVK_FONT_COPY tex=%p sub=all box=0,0,0:%u,%u,1 frame=%llu", (void*)d,
        d->width, d->height, (unsigned long long)frames);
    transition(s, VkImageSubresourceRange{s->aspect, 0, mips, 0, layers}, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    if (d->usage != d3d::USAGE_STAGING) transition(d, VkImageSubresourceRange{d->aspect, 0, mips, 0, layers}, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    barriers.flush(cmd_);
    if (d->usage == d3d::USAGE_STAGING) {
        std::vector<VkBufferImageCopy> copies;
        const Format& f = format(d->dxgi);
        for (uint32_t layer = 0; layer < layers; ++layer)
            for (uint32_t mip = 0; mip < mips; ++mip) {
                uint32_t sub = layer * d->mips + mip;
                VkBufferImageCopy c{};
                c.bufferOffset = d->sub_offset[sub];
                c.bufferRowLength = d->sub_pitch[sub] / f.bytes * f.block;
                c.imageSubresource = VkImageSubresourceLayers{s->aspect & (VK_IMAGE_ASPECT_COLOR_BIT | VK_IMAGE_ASPECT_DEPTH_BIT), mip, layer, 1};
                c.imageExtent = VkExtent3D{s->sub_width(mip), s->sub_height(mip), s->sub_depth(mip)};
                copies.push_back(c);
            }
        vk.vkCmdCopyImageToBuffer(cmd_, s->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->linear, uint32_t(copies.size()), copies.data());
        VkMemoryBarrier mem{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mem.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; mem.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vk.vkCmdPipelineBarrier(cmd_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mem, 0, nullptr, 0, nullptr);
    } else if (d->shrink != s->shrink && (d->runtime_atlas || s->runtime_atlas) &&
               format(d->dxgi).block == 1 && format(s->dxgi).block == 1 &&
               format(d->dxgi).bytes == 4 && format(s->dxgi).bytes == 4 &&
               d->samples == 1 && s->samples == 1 && d->aspect == VK_IMAGE_ASPECT_COLOR_BIT && s->aspect == VK_IMAGE_ASPECT_COLOR_BIT) {
        VkImageBlit b{};
        b.srcSubresource = {s->aspect, 0, 0, 1}; b.dstSubresource = {d->aspect, 0, 0, 1};
        b.srcOffsets[1] = {int32_t(s->width), int32_t(s->height), 1};
        b.dstOffsets[1] = {int32_t(d->width), int32_t(d->height), 1};
        vk.vkCmdBlitImage(cmd_, s->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR);
    } else {
        std::vector<VkImageCopy> copies;
        for (uint32_t mip = 0; mip < mips; ++mip) {
            VkImageCopy c{};
            c.srcSubresource = VkImageSubresourceLayers{s->aspect, mip, 0, layers};
            c.dstSubresource = VkImageSubresourceLayers{d->aspect, mip, 0, layers};
            c.extent = VkExtent3D{d->sub_width(mip), d->sub_height(mip), d->sub_depth(mip)};
            if (d->shrink != s->shrink)   /* interface art made smaller at creation: copy what both hold */
                c.extent = VkExtent3D{std::min(d->sub_width(mip), s->sub_width(mip)), std::min(d->sub_height(mip), s->sub_height(mip)),
                                      std::min(d->sub_depth(mip), s->sub_depth(mip))};
            copies.push_back(c);
        }
        vk.vkCmdCopyImage(cmd_, s->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(copies.size()), copies.data());
    }
    use(d); use(s);
}

void Context::copy_region(Resource* dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z, Resource* src, uint32_t src_sub, const d3d::BOX* box) {
    memory_checkpoint(true);
    if (!dst || !src || dst->kind == Kind::Buffer || src->kind == Kind::Buffer) { if (dst && src) copy_resource(dst, src); return; }
    auto* destination = static_cast<Texture*>(dst); auto* source = static_cast<Texture*>(src);
    if (source->usage == d3d::USAGE_STAGING) {
        if (src_sub >= source->mips * source->layers || dst_sub >= destination->mips * destination->layers) return;
        uint32_t mip = src_sub % source->mips;
        const Format& f = format(source->dxgi);
        uint32_t left = box ? box->left : 0, top = box ? box->top : 0, front = box ? box->front : 0;
        uint32_t w = box ? box->right - left : source->sub_width(mip), h = box ? box->bottom - top : source->sub_height(mip);
        uint32_t depth = box ? box->back - front : source->sub_depth(mip);
        uint32_t slice = source->sub_pitch[src_sub] * row_count(f, source->sub_height(mip));
        wait_for(source);
        d3d::BOX target{x, y, z, x + w, y + h, z + depth};
        update_subresource(destination, dst_sub, &target, source->linear_memory.mapped + source->sub_offset[src_sub] +
            size_t(front) * slice + size_t(top / f.block) * source->sub_pitch[src_sub] + size_t(left / f.block) * f.bytes,
            source->sub_pitch[src_sub], slice);
        return;
    }
    if (tracing) {
        auto* d = static_cast<Texture*>(dst); auto* s = static_cast<Texture*>(src);
        log("RDVK_TRACE copy_region dst=%p:%u:%ux%u:u%u sub%u at %u,%u src=%p:%u:%ux%u:u%u sub%u box=%d", static_cast<void*>(d), d->dxgi, d->width, d->height,
            d->usage, dst_sub, x, y, static_cast<void*>(s), s->dxgi, s->width, s->height, s->usage, src_sub, int(box != nullptr));
    }
    end_pass(PE_COPY_REGION);
    cmd_ = gpu.cmd();
    auto* d = static_cast<Texture*>(dst); auto* s = static_cast<Texture*>(src);
    uint32_t smip = src_sub % s->mips, slayer = src_sub / s->mips, dmip = dst_sub % d->mips, dlayer = dst_sub / d->mips;
    VkImageCopy c{};
    c.srcSubresource = VkImageSubresourceLayers{s->aspect, smip, slayer, 1};
    c.dstSubresource = VkImageSubresourceLayers{d->aspect, dmip, dlayer, 1};
    c.srcOffset = box ? VkOffset3D{int32_t(box->left), int32_t(box->top), int32_t(box->front)} : VkOffset3D{0, 0, 0};
    c.dstOffset = VkOffset3D{int32_t(x), int32_t(y), int32_t(z)};
    c.extent = box ? VkExtent3D{box->right - box->left, box->bottom - box->top, box->back - box->front}
                   : VkExtent3D{s->sub_width(smip), s->sub_height(smip), s->sub_depth(smip)};
    if ((d->runtime_atlas || s->runtime_atlas) && format(d->dxgi).block == 1 && format(s->dxgi).block == 1 &&
        format(d->dxgi).bytes == 4 && format(s->dxgi).bytes == 4 && d->samples == 1 && s->samples == 1 &&
        d->aspect == VK_IMAGE_ASPECT_COLOR_BIT && s->aspect == VK_IMAGE_ASPECT_COLOR_BIT) {
        uint32_t left = box ? box->left : 0, top = box ? box->top : 0;
        uint32_t right = box ? box->right : (s->shrink ? s->source_width : s->sub_width(smip));
        uint32_t bottom = box ? box->bottom : (s->shrink ? s->source_height : s->sub_height(smip));
        if (right <= left || bottom <= top) return;
        VkImageBlit b{};
        b.srcSubresource = c.srcSubresource; b.dstSubresource = c.dstSubresource;
        // Floor origins and ceil ends so one-pixel edge updates do not vanish.
        auto end = [](uint64_t v, unsigned shift, uint32_t size) {
            return int32_t(std::min<uint64_t>((v + (1u << shift) - 1) >> shift, size));
        };
        b.srcOffsets[0] = {int32_t(left >> s->shrink), int32_t(top >> s->shrink), 0};
        b.srcOffsets[1] = {end(right, s->shrink, s->sub_width(smip)), end(bottom, s->shrink, s->sub_height(smip)), 1};
        b.dstOffsets[0] = {int32_t(x >> d->shrink), int32_t(y >> d->shrink), 0};
        b.dstOffsets[1] = {end(uint64_t(x) + right - left, d->shrink, d->sub_width(dmip)), end(uint64_t(y) + bottom - top, d->shrink, d->sub_height(dmip)), 1};
        if (b.srcOffsets[0].x >= b.srcOffsets[1].x || b.srcOffsets[0].y >= b.srcOffsets[1].y ||
            b.dstOffsets[0].x >= b.dstOffsets[1].x || b.dstOffsets[0].y >= b.dstOffsets[1].y) return;
        transition(s, {s->aspect, smip, 1, slayer, 1}, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        transition(d, {d->aspect, dmip, 1, dlayer, 1}, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        barriers.flush(cmd_);
        vk.vkCmdBlitImage(cmd_, s->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR);
        use(d); use(s);
        return;
    }
    if (d->shrink || s->shrink) {
        auto room = [](uint32_t size, int32_t at) { return at < 0 || uint32_t(at) >= size ? 0u : size - uint32_t(at); };
        c.extent.width = std::min({c.extent.width, room(s->sub_width(smip), c.srcOffset.x), room(d->sub_width(dmip), c.dstOffset.x)});
        c.extent.height = std::min({c.extent.height, room(s->sub_height(smip), c.srcOffset.y), room(d->sub_height(dmip), c.dstOffset.y)});
        if (!c.extent.width || !c.extent.height) return;
    }
    if (d->font_owner) log("RDVK_FONT_COPY tex=%p sub=%u box=%u,%u,%u:%u,%u,%u frame=%llu", (void*)d,
        dst_sub, x, y, z, x + c.extent.width, y + c.extent.height, z + c.extent.depth, (unsigned long long)frames);
    transition(s, VkImageSubresourceRange{s->aspect, smip, 1, slayer, 1}, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    if (d->usage == d3d::USAGE_STAGING) {
        const Format& f = format(d->dxgi);
        VkBufferImageCopy read{};
        read.bufferOffset = d->sub_offset[dst_sub] +
            (VkDeviceSize(z) * row_count(f, d->sub_height(dmip)) + y / f.block) * d->sub_pitch[dst_sub] + x / f.block * f.bytes;
        read.bufferRowLength = d->sub_pitch[dst_sub] / f.bytes * f.block;
        read.bufferImageHeight = row_count(f, d->sub_height(dmip)) * f.block;
        read.imageSubresource = c.srcSubresource; read.imageOffset = c.srcOffset; read.imageExtent = c.extent;
        barriers.flush(cmd_);
        vk.vkCmdCopyImageToBuffer(cmd_, s->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->linear, 1, &read);
        use(d); use(s); return;
    }
    transition(d, VkImageSubresourceRange{d->aspect, dmip, 1, dlayer, 1}, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    barriers.flush(cmd_);
    vk.vkCmdCopyImage(cmd_, s->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    use(d); use(s);
}

void Context::generate_mips(View* srv) {
    memory_checkpoint(true);
    if (!srv || !srv->texture) return;
    Texture* t = srv->texture;
    end_pass(PE_MIPS);
    cmd_ = gpu.cmd();
    uint32_t base = srv->range.baseMipLevel, levels = srv->range.levelCount;
    uint32_t first_layer = srv->range.baseArrayLayer, layers = srv->range.layerCount;
    for (uint32_t m = base + 1; m < base + levels; ++m) {
        transition(t, VkImageSubresourceRange{t->aspect, m - 1, 1, first_layer, layers}, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        transition(t, VkImageSubresourceRange{t->aspect, m, 1, first_layer, layers}, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        barriers.flush(cmd_);
        VkImageBlit blit{};
        blit.srcSubresource = VkImageSubresourceLayers{t->aspect, m - 1, first_layer, layers};
        blit.srcOffsets[1] = VkOffset3D{int32_t(t->sub_width(m - 1)), int32_t(t->sub_height(m - 1)), int32_t(t->sub_depth(m - 1))};
        blit.dstSubresource = VkImageSubresourceLayers{t->aspect, m, first_layer, layers};
        blit.dstOffsets[1] = VkOffset3D{int32_t(t->sub_width(m)), int32_t(t->sub_height(m)), int32_t(t->sub_depth(m))};
        vk.vkCmdBlitImage(cmd_, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    }
    transition(t, VkImageSubresourceRange{t->aspect, base, levels, first_layer, layers}, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    use(t);
}

/* CPU access to a resource the GPU may still use: commands still being recorded are submitted
 * through flush() (the context's command-buffer caches start over), then the CPU waits. */
void Context::wait_for(Resource* r) {
    end_pass(PE_WAIT);
    ++gpu.sync.map_staging;
    if (r->last_use >= gpu.serial()) flush();
    if (r->last_use <= gpu.completed()) return;
    timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    gpu.wait_serial(r->last_use);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ++gpu.sync.map_waits;
    gpu.sync.map_wait_ns += uint64_t(t1.tv_sec - t0.tv_sec) * 1000000000ull + uint64_t(t1.tv_nsec - t0.tv_nsec);
}

void Context::flush() {
    end_pass(PE_FLUSH);
    barriers.flush(gpu.cmd());
    gpu.submit();
    cmd_ = gpu.cmd();
    reset_command_state();
}
namespace {
int world_map_snapshot() {
    // Resolve through the known runtime callback's DSO, including RTLD_LOCAL loads. No ABI bump
    // and no render-thread reads of mutable guest camera pointers. Older hosts fail closed.
    using Getter=int(*)(void);
    static Getter getter=[]()->Getter {
        Getter result=nullptr;Dl_info info{};
        if(host&&host->static_target&&dladdr(reinterpret_cast<void*>(host->static_target),&info)&&info.dli_fname){
            void* module=dlopen(info.dli_fname,RTLD_NOW|RTLD_NOLOAD);
            if(module){result=reinterpret_cast<Getter>(dlsym(module,"frostpunk_mobile_world_map_active"));dlclose(module);}}
        log("RDVK_MAP_TRIM callback=%d",int(result!=nullptr));return result;
    }();
    return getter?getter():0;
}
}
void Context::map_entry_checkpoint() {
    if(!load_map_trim())return;
    bool active=world_map_snapshot()!=0;
    if(!active){map_seen_=false;return;}
    if(map_seen_)return;
    map_seen_=true;
    FontPageStore::spill_checkpoint();
    // One checkpoint per city->map transition, not a city frame policy. Keep all scene images.
    gpu.log_load("map_trim_begin");gpu.request_scene_trim();uint64_t serial=gpu.serial();
    flush();gpu.wait_serial(serial);gpu.collect_garbage();unsigned count=gpu.trim_scene_pools();
    if (host && host->sound_pool_trim) host->sound_pool_trim();
    gpu.memory.log_usage("map_trim_end");log("RDVK_MAP_TRIM inactive_pools=%u refreshed_current=1 serial=%llu",count,(unsigned long long)serial);
}
void Context::memory_checkpoint(bool claim_recording_thread) {
    if(!gpu.recording_thread(claim_recording_thread))return;
    if(claim_recording_thread&&load_batch_ops()&&++load_ops_>=load_batch_ops()) {
        gpu.log_load("batch_pressure");flush();
    }
    /* Completed submissions can be freed with the limit at 0. The blocking flush below stays
     * pressure-only: it waits for the recording serial and is not a city-frame policy. */
    gpu.poll();gpu.collect_garbage();
    if(!load_garbage_limit())return;
    if(gpu.pending_garbage()<load_garbage_limit())return;
    /* Called before recording a new operation, or after completing object retirement. No loader
     * thread may finish the context's command buffer. A single real submission is enough: collect
     * completed slots directly instead of spinning three empty submissions to rotate slots. */
    gpu.poll();gpu.collect_garbage();
    if(gpu.pending_garbage()<load_garbage_limit())return;
    gpu.log_load("garbage_pressure_begin");
    uint64_t serial=gpu.serial();flush();gpu.wait_serial(serial);gpu.collect_garbage();
    gpu.memory.log_usage("garbage_pressure_end");
}

void Context::barrier(const VkImageMemoryBarrier& b, VkPipelineStageFlags src, VkPipelineStageFlags dst) {
    barriers.images.push_back(b);
    barriers.src |= src;
    barriers.dst |= dst;
}
void Context::flush_barriers() { barriers.flush(gpu.cmd()); }
void Context::reset_command_state() {
    load_ops_ = 0;
    bound_pipeline_ = VK_NULL_HANDLE;
    pushed_layout = nullptr;
    dyn = DynamicCache{};
    dirty_ = D_ALL;
}

void Context::forget(Object* o) {
    city_forget(o);
    layout_changed(); ++srv_epoch_;
    last_key_valid_ = false;
    for (auto& s : stage_) {
        for (auto& b : s.cb) if (b == o) b = nullptr;
        for (auto& v : s.srv) if (v == o) v = nullptr;
        for (auto& x : s.sampler) if (x == o) x = nullptr;
    }
    for (auto& v : uav_) if (v == o) v = nullptr;
    for (auto& v : vb_) if (v.buffer == o) v.buffer = nullptr;
    if (ib_ == o) ib_ = nullptr;
    for (auto& s : shader_) if (s == o) s = nullptr;
    if (o->kind >= Kind::VertexShader && o->kind <= Kind::ComputeShader) { layout_cache_.clear(); graphics_layout_ = nullptr; }
    if (layout_ == o) layout_ = nullptr;
    if (blend_ == o) blend_ = nullptr;
    if (depth_ == o) depth_ = nullptr;
    if (raster_ == o) raster_ = nullptr;
    bool target = dsv_ == o;
    for (auto& v : rtv_) target |= v == o;
    if (target) {
        end_pass(PE_FORGET);
        for (auto& v : rtv_) if (v == o) v = nullptr;
        if (dsv_ == o) dsv_ = nullptr;
    }
    if (o->kind == Kind::Texture1D || o->kind == Kind::Texture2D || o->kind == Kind::Texture3D)
        attachment_layouts_.erase(std::remove(attachment_layouts_.begin(), attachment_layouts_.end(), static_cast<Texture*>(o)), attachment_layouts_.end());
    dirty_ = D_ALL;
}
}  // namespace rdvk
