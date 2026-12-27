#ifndef FROSTPUNK_COMPAT_NEEDS_H
#define FROSTPUNK_COMPAT_NEEDS_H
/* What the renderer's Vulkan 1.1 profile (Gpu::init in android/vulkan/lib/device.cpp, caps.compat) needs from a system
 * driver below Vulkan 1.3. One definition for the renderer, the start gate (start_gate.h, startup_gpu.c) and the
 * launcher's driver check (tools/android_launcher.py builds this folder's headers into the probe). C and C++.
 * Include <vulkan/vulkan.h> before this file. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 1: a system driver below Vulkan 1.3 with these needs may start. 0: system drivers need Vulkan 1.3, in the game and in
 * the launcher at once. Experimental: on the one driver tested (Adreno 650, 1.1.128) the world map has no terrain, so
 * the launcher offers the row but never starts it by default (FrostpunkDevice.judge). */
#ifndef FP_SYSTEM_VULKAN_1_1
#define FP_SYSTEM_VULKAN_1_1 1
#endif

typedef struct {
    uint32_t loader_api, device_api;
    int android_surface, swapchain, memory_model_extension, memory_model, draw_parameters, graphics_compute_queue;
} FpCompatFacts;

/* The missing needs as "a,b"; returns their number. The profile asks for a Vulkan 1.1 instance on every device, so the
 * memory model always comes from its extension, also where the device itself has Vulkan 1.2. */
static inline int fp_compat_missing(const FpCompatFacts *f, char *out, size_t size) {
    const struct { int ok; const char *name; } needs[] = {
        {f->loader_api >= VK_API_VERSION_1_1, "Vulkan 1.1 loader"},
        {f->device_api >= VK_API_VERSION_1_1, "Vulkan 1.1"},
        {f->android_surface, "VK_KHR_android_surface"},
        {f->swapchain, "VK_KHR_swapchain"},
        {f->memory_model_extension, "VK_KHR_vulkan_memory_model"},
        {f->memory_model || !f->memory_model_extension, "vulkanMemoryModel"},
        {f->draw_parameters, "shaderDrawParameters"},
        {f->graphics_compute_queue, "graphics and compute queue"}};
    int missing = 0;
    size_t used = 0;
    if (size) out[0] = 0;
    for (size_t i = 0; i < sizeof needs / sizeof needs[0]; ++i) {
        if (needs[i].ok) continue;
        if (used < size) {
            int n = snprintf(out + used, size - used, "%s%s", missing ? "," : "", needs[i].name);
            if (n > 0) used += (size_t)n;
        }
        ++missing;
    }
    return missing;
}

static inline int fp_compat_listed(const VkExtensionProperties *list, uint32_t count, const char *name) {
    for (uint32_t i = 0; i < count; ++i) if (!strcmp(list[i].extensionName, name)) return 1;
    return 0;
}

/* Asks a driver for the facts. `instance` was created for Vulkan 1.1 or newer. A missing entry point is a missing need. */
static inline void fp_compat_query(PFN_vkGetInstanceProcAddr get, VkInstance instance, VkPhysicalDevice device,
                                   uint32_t device_api, FpCompatFacts *f) {
    memset(f, 0, sizeof *f);
    f->device_api = device_api;
    PFN_vkEnumerateInstanceVersion version = (PFN_vkEnumerateInstanceVersion)get(VK_NULL_HANDLE, "vkEnumerateInstanceVersion");
    if (!version || version(&f->loader_api) != VK_SUCCESS) f->loader_api = VK_API_VERSION_1_0;
    PFN_vkEnumerateInstanceExtensionProperties instance_list =
        (PFN_vkEnumerateInstanceExtensionProperties)get(VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties");
    PFN_vkEnumerateDeviceExtensionProperties device_list =
        (PFN_vkEnumerateDeviceExtensionProperties)get(instance, "vkEnumerateDeviceExtensionProperties");
    for (int pass = 0; pass < 2; ++pass) {
        uint32_t count = 0;
        VkResult result = VK_ERROR_UNKNOWN;
        if (pass ? device_list != NULL : instance_list != NULL)
            result = pass ? device_list(device, NULL, &count, NULL) : instance_list(NULL, &count, NULL);
        VkExtensionProperties *list = result == VK_SUCCESS && count ? (VkExtensionProperties *)calloc(count, sizeof *list) : NULL;
        if (!list) continue;
        result = pass ? device_list(device, NULL, &count, list) : instance_list(NULL, &count, list);
        if (result == VK_SUCCESS && pass) {
            f->swapchain = fp_compat_listed(list, count, "VK_KHR_swapchain");
            f->memory_model_extension = fp_compat_listed(list, count, "VK_KHR_vulkan_memory_model");
        } else if (result == VK_SUCCESS) {
            f->android_surface = fp_compat_listed(list, count, "VK_KHR_surface") && fp_compat_listed(list, count, "VK_KHR_android_surface");
        }
        free(list);
    }
    PFN_vkGetPhysicalDeviceFeatures2 features2 = (PFN_vkGetPhysicalDeviceFeatures2)get(instance, "vkGetPhysicalDeviceFeatures2");
    if (features2 && f->loader_api >= VK_API_VERSION_1_1 && device_api >= VK_API_VERSION_1_1) {
        VkPhysicalDeviceVulkanMemoryModelFeatures memory;
        VkPhysicalDeviceShaderDrawParametersFeatures draw;
        VkPhysicalDeviceFeatures2 query;
        memset(&memory, 0, sizeof memory); memset(&draw, 0, sizeof draw); memset(&query, 0, sizeof query);
        memory.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES;
        draw.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES;
        query.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        query.pNext = &draw;
        if (f->memory_model_extension) draw.pNext = &memory;
        features2(device, &query);
        f->memory_model = memory.vulkanMemoryModel != VK_FALSE;
        f->draw_parameters = draw.shaderDrawParameters != VK_FALSE;
    }
    PFN_vkGetPhysicalDeviceQueueFamilyProperties queues =
        (PFN_vkGetPhysicalDeviceQueueFamilyProperties)get(instance, "vkGetPhysicalDeviceQueueFamilyProperties");
    if (queues) {
        const VkQueueFlags both = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
        uint32_t count = 0;
        queues(device, &count, NULL);
        VkQueueFamilyProperties *list = count ? (VkQueueFamilyProperties *)calloc(count, sizeof *list) : NULL;
        if (list) {
            queues(device, &count, list);
            for (uint32_t i = 0; i < count; ++i)
                if (list[i].queueCount && (list[i].queueFlags & both) == both) f->graphics_compute_queue = 1;
            free(list);
        }
    }
}
#endif
