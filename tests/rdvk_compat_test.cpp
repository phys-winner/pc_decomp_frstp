/* Host tests with Vulkan dispatch stubs: no Vulkan driver or Android device required. */
#include <cassert>
#include <cstring>
#include <fstream>
#include <iterator>
#include "compat_render.h"
#include "shader_interface.h"

namespace rdvk {
Vk vk;
Gpu gpu;
Gpu::~Gpu() {}
std::vector<std::function<void()>> retired;
void Gpu::defer(std::function<void()> callback, uint64_t) { retired.push_back(std::move(callback)); }
void vk_check(VkResult result, const char*) { assert(result == VK_SUCCESS); }
}
using namespace rdvk;
static unsigned pass_count, framebuffer_count, framebuffer_destroyed, pass_destroyed;
static VkAttachmentDescription attachments[9];
static VkAttachmentReference refs[8];
static VkClearValue clear_values[9];
static uint32_t attachment_count, ref_count, clear_count;

static VKAPI_ATTR VkResult VKAPI_CALL create_pass(VkDevice, const VkRenderPassCreateInfo* info,
                                                 const VkAllocationCallbacks*, VkRenderPass* out) {
    attachment_count = info->attachmentCount;
    std::memcpy(attachments, info->pAttachments, attachment_count * sizeof(*attachments));
    ref_count = info->pSubpasses[0].colorAttachmentCount;
    std::memcpy(refs, info->pSubpasses[0].pColorAttachments, ref_count * sizeof(*refs));
    *out = reinterpret_cast<VkRenderPass>(uintptr_t(++pass_count));
    return VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL create_framebuffer(VkDevice, const VkFramebufferCreateInfo* info,
                                                        const VkAllocationCallbacks*, VkFramebuffer* out) {
    assert(info->attachmentCount == 3 && info->width == 640 && info->height == 360 && info->layers == 1);
    assert(info->pAttachments[0] == reinterpret_cast<VkImageView>(uintptr_t(10)));
    assert(info->pAttachments[1] == reinterpret_cast<VkImageView>(uintptr_t(12)));
    assert(info->pAttachments[2] == reinterpret_cast<VkImageView>(uintptr_t(13)));
    *out = reinterpret_cast<VkFramebuffer>(uintptr_t(++framebuffer_count)); return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL begin_pass(VkCommandBuffer, const VkRenderPassBeginInfo* info, VkSubpassContents contents) {
    assert(contents == VK_SUBPASS_CONTENTS_INLINE);
    clear_count = info->clearValueCount;
    std::memcpy(clear_values, info->pClearValues, clear_count * sizeof(*clear_values));
}
static VKAPI_ATTR void VKAPI_CALL destroy_framebuffer(VkDevice, VkFramebuffer, const VkAllocationCallbacks*) { ++framebuffer_destroyed; }
static VKAPI_ATTR void VKAPI_CALL destroy_pass(VkDevice, VkRenderPass, const VkAllocationCallbacks*) { ++pass_destroyed; }

int main(int argc, char** argv) {
    GraphicsKey a, b;
    assert(a.bytes() == 128 && a == b);
    b.compat_stride[2] = 20; assert(a == b); b = a;
    a.compat_profile = b.compat_profile = 1;
    a.compat_stride[2] = 20; assert(!(a == b)); b = a;
    a.compat_depth_write = 1; assert(!(a == b)); b = a;
    a.compat_topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; assert(!(a == b));
    vk.vkCreateRenderPass = create_pass; vk.vkDestroyRenderPass = destroy_pass;
    vk.vkCreateFramebuffer = create_framebuffer; vk.vkDestroyFramebuffer = destroy_framebuffer;
    vk.vkCmdBeginRenderPass = begin_pass;
    GraphicsKey key; key.color_count = 3;
    key.color[0] = VK_FORMAT_R8G8B8A8_UNORM; key.color[2] = VK_FORMAT_B8G8R8A8_UNORM;
    key.depth = VK_FORMAT_D24_UNORM_S8_UINT; key.stencil = 1;
    auto canonical = compat_render_pass(key);
    assert(attachment_count == 3 && ref_count == 3 && refs[1].attachment == VK_ATTACHMENT_UNUSED);
    assert(refs[0].attachment == 0 && refs[2].attachment == 1);
    VkRenderingAttachmentInfo color[3]{};
    for (unsigned i : {0u, 2u}) {
        color[i].imageView = reinterpret_cast<VkImageView>(uintptr_t(10 + i));
        color[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color[i].clearValue.color.uint32[0] = 100 + i;
    }
    VkRenderingAttachmentInfo depth{};
    depth.imageView = reinterpret_cast<VkImageView>(uintptr_t(13));
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; depth.clearValue.depthStencil.stencil = 7;
    VkRenderingAttachmentInfo stencil = depth; stencil.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    VkRenderingInfo info{}; info.renderArea.extent = {640, 360}; info.colorAttachmentCount = 3;
    info.pColorAttachments = color; info.pDepthAttachment = &depth; info.pStencilAttachment = &stencil;
    compat_begin_pass(VK_NULL_HANDLE, key, info);
    compat_begin_pass(VK_NULL_HANDLE, key, info);
    assert(pass_count == 2 && framebuffer_count == 1 && clear_count == 3);
    assert(clear_values[0].color.uint32[0] == 100 && clear_values[1].color.uint32[0] == 102);
    assert(clear_values[2].depthStencil.stencil == 7);
    assert(attachments[2].initialLayout == depth.imageLayout && attachments[2].stencilLoadOp == VK_ATTACHMENT_LOAD_OP_CLEAR);
    assert(compat_render_pass(key) == canonical);
    for (auto& callback : retired) callback();
    assert(framebuffer_destroyed == 1); compat_render_destroy(); assert(pass_destroyed == 2);
    /* Optional corpus mode: widen fragment inputs through the actual production transformer. */
    if (argc == 3) {
        std::ifstream stream(argv[1], std::ios::binary);
        std::vector<char> bytes{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
        std::vector<uint32_t> code(bytes.size() / 4); std::memcpy(code.data(), bytes.data(), bytes.size());
        ShaderOutputWidths outputs; outputs.fill(4); uint32_t locations;
        auto patched = match_shader_inputs(code, outputs, locations);
        if (!patched.empty()) code = std::move(patched);
        std::ofstream out(argv[2], std::ios::binary); out.write(reinterpret_cast<const char*>(code.data()), code.size() * 4);
    }
}
