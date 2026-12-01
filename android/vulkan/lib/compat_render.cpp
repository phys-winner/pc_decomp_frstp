#include "compat_render.h"
#include <map>
#include <mutex>
#include <vector>
#include "rdvk.h"

namespace rdvk {
namespace {
std::mutex pass_mutex;
std::map<std::vector<uint64_t>, VkRenderPass> passes;
std::map<std::vector<uint64_t>, VkFramebuffer> framebuffers;
}

VkRenderPass compat_render_pass(const GraphicsKey& key, const VkRenderingAttachmentInfo* colors,
                               const VkRenderingAttachmentInfo* depth, const VkRenderingAttachmentInfo* stencil) {
    std::vector<uint64_t> cache_key{key.color_count, key.samples, uint64_t(key.depth), key.stencil};
    VkAttachmentDescription attachments[9]{};
    VkAttachmentReference refs[8]{};
    VkAttachmentReference ds{VK_ATTACHMENT_UNUSED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    uint32_t count = 0;
    for (uint32_t i = 0; i < key.color_count; ++i) {
        const auto* c = colors ? &colors[i] : nullptr;
        VkAttachmentLoadOp load = c ? c->loadOp : VK_ATTACHMENT_LOAD_OP_LOAD;
        VkImageLayout layout = c ? c->imageLayout : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        cache_key.insert(cache_key.end(), {uint64_t(key.color[i]), uint64_t(load), uint64_t(layout)});
        refs[i] = {VK_ATTACHMENT_UNUSED, layout};
        if (key.color[i] == VK_FORMAT_UNDEFINED) continue;
        refs[i].attachment = count;
        auto& a = attachments[count++];
        a.format = key.color[i]; a.samples = VkSampleCountFlagBits(key.samples);
        a.loadOp = load; a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        a.initialLayout = a.finalLayout = layout;
    }
    if (key.depth != VK_FORMAT_UNDEFINED) {
        auto& a = attachments[count];
        a.format = key.depth; a.samples = VkSampleCountFlagBits(key.samples);
        a.loadOp = depth ? depth->loadOp : VK_ATTACHMENT_LOAD_OP_LOAD;
        a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        a.stencilLoadOp = stencil ? stencil->loadOp : VK_ATTACHMENT_LOAD_OP_LOAD;
        a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
        a.initialLayout = a.finalLayout = depth ? depth->imageLayout : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        ds = {count++, a.initialLayout};
        cache_key.insert(cache_key.end(), {uint64_t(a.loadOp), uint64_t(a.stencilLoadOp), uint64_t(a.initialLayout)});
    }
    std::lock_guard lock(pass_mutex);
    auto found = passes.find(cache_key);
    if (found != passes.end()) return found->second;
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = key.color_count; subpass.pColorAttachments = refs;
    subpass.pDepthStencilAttachment = key.depth != VK_FORMAT_UNDEFINED ? &ds : nullptr;
    VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    info.attachmentCount = count; info.pAttachments = attachments;
    info.subpassCount = 1; info.pSubpasses = &subpass;
    /* All transitions/dependencies are emitted outside the pass by Context, just as in modern mode. */
    VkRenderPass pass = VK_NULL_HANDLE;
    vk_check(vk.vkCreateRenderPass(gpu.device, &info, nullptr, &pass), "vkCreateRenderPass(compat)");
    passes.emplace(std::move(cache_key), pass);
    return pass;
}

void compat_begin_pass(VkCommandBuffer cmd, const GraphicsKey& key, const VkRenderingInfo& rendering) {
    VkRenderPass pass = compat_render_pass(key, rendering.pColorAttachments, rendering.pDepthAttachment, rendering.pStencilAttachment);
    VkImageView views[9]{}; VkClearValue clear[9]{};
    uint32_t count = 0;
    std::vector<uint64_t> cache_key{gpu.serial(), reinterpret_cast<uint64_t>(pass), rendering.renderArea.extent.width,
                                    rendering.renderArea.extent.height};
    for (uint32_t i = 0; i < key.color_count; ++i) {
        if (key.color[i] == VK_FORMAT_UNDEFINED) continue;
        views[count] = rendering.pColorAttachments[i].imageView;
        clear[count++] = rendering.pColorAttachments[i].clearValue;
    }
    if (rendering.pDepthAttachment) {
        views[count] = rendering.pDepthAttachment->imageView;
        clear[count++] = rendering.pDepthAttachment->clearValue;
    }
    for (uint32_t i = 0; i < count; ++i) cache_key.push_back(reinterpret_cast<uint64_t>(views[i]));
    VkFramebuffer framebuffer;
    {
        std::lock_guard lock(pass_mutex);
        auto found = framebuffers.find(cache_key);
        if (found == framebuffers.end()) {
            VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            info.renderPass = pass; info.attachmentCount = count; info.pAttachments = views;
            info.width = rendering.renderArea.extent.width; info.height = rendering.renderArea.extent.height; info.layers = 1;
            vk_check(vk.vkCreateFramebuffer(gpu.device, &info, nullptr, &framebuffer), "vkCreateFramebuffer(compat)");
            framebuffers.emplace(cache_key, framebuffer);
            /* Cache only within a submission: never retain a framebuffer past its image views' lifetime. */
            gpu.defer([cache_key, framebuffer] {
                std::lock_guard lock(pass_mutex);
                vk.vkDestroyFramebuffer(gpu.device, framebuffer, nullptr);
                framebuffers.erase(cache_key);
            });
        } else framebuffer = found->second;
    }
    VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    info.renderPass = pass; info.framebuffer = framebuffer; info.renderArea = rendering.renderArea;
    info.clearValueCount = count; info.pClearValues = clear;
    vk.vkCmdBeginRenderPass(cmd, &info, VK_SUBPASS_CONTENTS_INLINE);
}

void compat_render_destroy() {
    std::lock_guard lock(pass_mutex);
    for (const auto& p : passes) vk.vkDestroyRenderPass(gpu.device, p.second, nullptr);
    passes.clear();
}
}
