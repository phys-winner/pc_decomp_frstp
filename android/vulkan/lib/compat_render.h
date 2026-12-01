#pragma once
#include "pipeline.h"
namespace rdvk {
/* Classic render passes. Load/store/layout differences do not change pipeline compatibility. */
VkRenderPass compat_render_pass(const GraphicsKey& key, const VkRenderingAttachmentInfo* colors = nullptr,
                               const VkRenderingAttachmentInfo* depth = nullptr, const VkRenderingAttachmentInfo* stencil = nullptr);
void compat_begin_pass(VkCommandBuffer cmd, const GraphicsKey& key, const VkRenderingInfo& rendering);
void compat_render_destroy();
}
