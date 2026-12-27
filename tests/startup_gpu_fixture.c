#define VK_NO_PROTOTYPES
#include "startup_gpu.h"
#include "compat_needs.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static VkPhysicalDeviceProperties properties;
static VkPhysicalDeviceFeatures features;
static VkDriverId driver_id;
static VkFormat missing_format, missing_format2;
static unsigned configured, destroyed;
/* What a driver offers for the renderer's Vulkan 1.1 profile (android/gpu/compat_needs.h). */
static struct { uint32_t loader; int swapchain, memory_extension, memory_model, draw_parameters; VkQueueFlags queue; } compat;
static char refusal[700];
static PFN_vkVoidFunction VKAPI_CALL provider(VkInstance instance, const char *name);

PFN_vkGetInstanceProcAddr frostpunk_gpu_open(const char *runtime, const char *driver,
    char *error, size_t size) {
    (void)runtime; (void)driver; (void)error; (void)size;
    return provider;
}
void win64_d3d11_configure(PFN_vkGetInstanceProcAddr get, void *window) {
    assert(get == provider && window == (void *)0x1234);
    ++configured;
}
static VkResult VKAPI_CALL create(const VkInstanceCreateInfo *info,
    const VkAllocationCallbacks *allocator, VkInstance *instance) {
    (void)allocator;
    assert(info->pApplicationInfo->apiVersion == VK_API_VERSION_1_3 || info->pApplicationInfo->apiVersion == compat.loader);
    *instance = (VkInstance)1;
    return VK_SUCCESS;
}
static void VKAPI_CALL destroy(VkInstance instance, const VkAllocationCallbacks *allocator) {
    (void)allocator; assert(instance == (VkInstance)1); ++destroyed;
}
static VkResult VKAPI_CALL enumerate(VkInstance instance, uint32_t *count, VkPhysicalDevice *device) {
    assert(instance == (VkInstance)1);
    *count = 1;
    if (device) *device = (VkPhysicalDevice)2;
    return VK_SUCCESS;
}
static void VKAPI_CALL get_properties(VkPhysicalDevice device, VkPhysicalDeviceProperties2 *out) {
    assert(device == (VkPhysicalDevice)2);
    out->properties = properties;
    ((VkPhysicalDeviceDriverProperties *)out->pNext)->driverID = driver_id;
}
static void VKAPI_CALL get_features(VkPhysicalDevice device, VkPhysicalDeviceFeatures *out) {
    assert(device == (VkPhysicalDevice)2); *out = features;
}
static void VKAPI_CALL get_format(VkPhysicalDevice device, VkFormat format, VkFormatProperties *out) {
    assert(device == (VkPhysicalDevice)2);
    out->optimalTilingFeatures = format == missing_format || format == missing_format2 ? 0 : VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
}
static VkResult VKAPI_CALL loader_version(uint32_t *version) { *version = compat.loader; return VK_SUCCESS; }
static VkResult list_names(const char *const *names, uint32_t total, uint32_t *count, VkExtensionProperties *out) {
    uint32_t used = 0;
    for (uint32_t i = 0; i < total; ++i) if (names[i]) {
        if (out) { assert(used < *count); snprintf(out[used].extensionName, sizeof(out[used].extensionName), "%s", names[i]); }
        ++used;
    }
    *count = used;
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL instance_extensions(const char *layer, uint32_t *count, VkExtensionProperties *out) {
    const char *names[] = {"VK_KHR_surface", "VK_KHR_android_surface"};
    (void)layer; return list_names(names, 2, count, out);
}
static VkResult VKAPI_CALL device_extensions(VkPhysicalDevice device, const char *layer, uint32_t *count, VkExtensionProperties *out) {
    const char *names[] = {"VK_KHR_maintenance1", compat.swapchain ? "VK_KHR_swapchain" : NULL, compat.memory_extension ? "VK_KHR_vulkan_memory_model" : NULL};
    assert(device == (VkPhysicalDevice)2); (void)layer; return list_names(names, 3, count, out);
}
static void VKAPI_CALL get_features2(VkPhysicalDevice device, VkPhysicalDeviceFeatures2 *out) {
    assert(device == (VkPhysicalDevice)2);
    out->features = features;
    for (VkBaseOutStructure *next = out->pNext; next; next = next->pNext) {
        if (next->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES)
            ((VkPhysicalDeviceShaderDrawParametersFeatures *)next)->shaderDrawParameters = compat.draw_parameters;
        else if (next->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES) {
            assert(compat.memory_extension);
            ((VkPhysicalDeviceVulkanMemoryModelFeatures *)next)->vulkanMemoryModel = compat.memory_model;
        }
    }
}
static void VKAPI_CALL get_queues(VkPhysicalDevice device, uint32_t *count, VkQueueFamilyProperties *out) {
    assert(device == (VkPhysicalDevice)2);
    if (out) { assert(*count >= 1); out->queueCount = 1; out->queueFlags = compat.queue; }
    *count = 1;
}
static PFN_vkVoidFunction VKAPI_CALL provider(VkInstance instance, const char *name) {
    (void)instance;
#define PROC(n, f) if (!strcmp(name, n)) return (PFN_vkVoidFunction)f
    PROC("vkCreateInstance", create);
    PROC("vkDestroyInstance", destroy);
    PROC("vkEnumeratePhysicalDevices", enumerate);
    PROC("vkGetPhysicalDeviceProperties2", get_properties);
    PROC("vkGetPhysicalDeviceFeatures", get_features);
    PROC("vkGetPhysicalDeviceFormatProperties", get_format);
    PROC("vkEnumerateInstanceVersion", loader_version);
    PROC("vkEnumerateInstanceExtensionProperties", instance_extensions);
    PROC("vkEnumerateDeviceExtensionProperties", device_extensions);
    PROC("vkGetPhysicalDeviceFeatures2", get_features2);
    PROC("vkGetPhysicalDeviceQueueFamilyProperties", get_queues);
#undef PROC
    return NULL;
}
static void expect(int accepted) {
    unsigned before = configured, instances = destroyed;
    assert(frostpunk_startup_gpu_configure(provider, (void *)0x1234) == accepted);
    assert(configured == before + accepted && destroyed == instances + 1);
}
/* A refusal has to name its reason: the text the launcher shows after the failed start. */
static void refused(const char *reason) {
    FILE *record = freopen("startup_gpu_fixture.txt", "w+", stderr);
    assert(record);
    expect(0);
    fflush(record); rewind(record);
    size_t size = fread(refusal, 1, sizeof(refusal) - 1, record);
    refusal[size] = 0;
    if (!strstr(refusal, reason)) { printf("expected \"%s\" in: %s\n", reason, refusal); exit(1); }
}
static void compat_reset(void) {
    compat.loader = VK_API_VERSION_1_1; compat.swapchain = compat.memory_extension = compat.memory_model = compat.draw_parameters = 1;
    compat.queue = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT;
}
/* Android's own drivers below Vulkan 1.3: accepted only where the renderer's 1.1 profile can run. */
static void system_below_13(int system) {
    const struct { VkDriverId id; uint32_t vendor; } drivers[] = {{VK_DRIVER_ID_ARM_PROPRIETARY, 0x13b5},
        {VK_DRIVER_ID_IMAGINATION_PROPRIETARY, 0x1010}, {VK_DRIVER_ID_QUALCOMM_PROPRIETARY, 0x5143}, {VK_DRIVER_ID_SAMSUNG_PROPRIETARY, 0x144d}};
    memset(&features, 0, sizeof(features));
    features.textureCompressionASTC_LDR = features.textureCompressionETC2 = VK_TRUE;
    missing_format = missing_format2 = VK_FORMAT_UNDEFINED;
    putenv("FROSTPUNK_VULKAN_DRIVER=system");
    for (unsigned i = 0; i < 4; ++i) for (uint32_t api = VK_API_VERSION_1_1; api <= VK_API_VERSION_1_2; api += VK_API_VERSION_1_2 - VK_API_VERSION_1_1) {
        driver_id = drivers[i].id; properties.vendorID = drivers[i].vendor; properties.apiVersion = api + 128;
        compat_reset();
        if (system && !FP_SYSTEM_VULKAN_1_1) { refused("it lacks Vulkan 1.3\n"); continue; }
        expect(system);
        driver_id = 0; expect(system && api == VK_API_VERSION_1_1); /* no VK_KHR_driver_properties: the vendor decides */
        driver_id = drivers[i].id;
        if (!system) continue;
        compat.memory_model = 0; refused("it lacks vulkanMemoryModel\n"); compat_reset();
        compat.memory_extension = 0; refused("it lacks VK_KHR_vulkan_memory_model\n"); compat_reset();
        compat.draw_parameters = 0; refused("it lacks shaderDrawParameters\n"); compat_reset();
        compat.swapchain = 0; refused("it lacks VK_KHR_swapchain\n"); compat_reset();
        compat.queue = VK_QUEUE_GRAPHICS_BIT; refused("it lacks graphics and compute queue\n"); compat_reset();
        compat.loader = VK_API_VERSION_1_0; compat.draw_parameters = 0; refused("it lacks Vulkan 1.1 loader,vulkanMemoryModel,shaderDrawParameters\n"); compat_reset();
        missing_format = VK_FORMAT_B8G8R8A8_UNORM; refused("it cannot sample B8G8R8A8"); missing_format = VK_FORMAT_UNDEFINED;
        properties.apiVersion = VK_API_VERSION_1_0; refused("it lacks Vulkan 1.1,vulkanMemoryModel,shaderDrawParameters\n");
        /* From Vulkan 1.3 on the profile's needs are not asked. */
        properties.apiVersion = VK_API_VERSION_1_3; memset(&compat, 0, sizeof(compat)); expect(1);
    }
    if (!system) return;
    /* The rows with a driver of their own keep Vulkan 1.3. */
    compat_reset(); properties.apiVersion = VK_API_VERSION_1_1 + 128; features.textureCompressionBC = VK_TRUE;
    driver_id = VK_DRIVER_ID_MESA_TURNIP; properties.vendorID = 0x5143; putenv("FROSTPUNK_VULKAN_DRIVER=turnip"); refused("it lacks Vulkan 1.3\n");
    driver_id = VK_DRIVER_ID_MESA_PANVK; properties.vendorID = 0x13b5; putenv("FROSTPUNK_VULKAN_DRIVER=panvk"); refused("it lacks Vulkan 1.3\n");
    driver_id = 0; refused("the port does not support this driver (vendor 0x13b5)"); /* an unnamed driver in a custom row */
    driver_id = VK_DRIVER_ID_MESA_RADV; properties.vendorID = 0x144d; putenv("FROSTPUNK_VULKAN_DRIVER=radv"); refused("it lacks Vulkan 1.3\n");
    putenv("FROSTPUNK_VULKAN_DRIVER=system"); refused("the port does not support this driver (vendor 0x144d)");
    driver_id = 25; properties.vendorID = 0x19e5; refused("the port does not support this driver (vendor 0x19e5)");
}
int main(void) {
#ifdef FP_GPU_SYSTEM
    const int system = 1;
#else
    const int system = 0;
#endif
    properties = (VkPhysicalDeviceProperties){.apiVersion = VK_API_VERSION_1_3,
        .vendorID = 0x1010, .deviceType = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU};
    features.textureCompressionASTC_LDR = VK_TRUE;
    driver_id = VK_DRIVER_ID_IMAGINATION_PROPRIETARY;
    assert(!frostpunk_startup_gpu_configure(NULL, NULL) && !configured);
    expect(system); /* PowerVR has ASTC without the BC feature. */
    properties.deviceType = VK_PHYSICAL_DEVICE_TYPE_CPU; expect(0);
    properties.deviceType = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    properties.apiVersion = VK_API_VERSION_1_2; expect(0);
    properties.apiVersion = VK_API_VERSION_1_3;
    features.textureCompressionASTC_LDR = VK_FALSE; expect(0);
    features.textureCompressionASTC_LDR = VK_TRUE;
    missing_format = VK_FORMAT_ASTC_4x4_UNORM_BLOCK; expect(0);
    missing_format = VK_FORMAT_B8G8R8A8_UNORM; expect(0);
    missing_format = VK_FORMAT_UNDEFINED;
    driver_id = VK_DRIVER_ID_ARM_PROPRIETARY; expect(0);
    properties.vendorID = 0x13b5; expect(system);
    properties.vendorID = 0x5143; driver_id = VK_DRIVER_ID_QUALCOMM_PROPRIETARY; expect(system); /* accepted since 24 November 2026 */
    driver_id = VK_DRIVER_ID_MESA_TURNIP; expect(0);
    features.textureCompressionBC = VK_TRUE; expect(1);
    missing_format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK; expect(0);
    missing_format = VK_FORMAT_BC3_UNORM_BLOCK; expect(0);
    missing_format = VK_FORMAT_UNDEFINED;
    /* Samsung Xclipse, stock driver: BC=0 ASTC=1 ETC2=1 (Xclipse 920) and BC=1 (Xclipse 960). */
    memset(&features, 0, sizeof(features));
    features.textureCompressionASTC_LDR = features.textureCompressionETC2 = VK_TRUE;
    properties.vendorID = 0x144d; driver_id = VK_DRIVER_ID_SAMSUNG_PROPRIETARY; expect(system);
    missing_format = VK_FORMAT_ASTC_4x4_UNORM_BLOCK; expect(system); /* ETC2 conversion */
    missing_format2 = VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK; expect(0);
    features.textureCompressionBC = VK_TRUE; expect(system); /* BC originals */
    features.textureCompressionBC = VK_FALSE;
    missing_format2 = VK_FORMAT_UNDEFINED; missing_format = VK_FORMAT_B8G8R8A8_UNORM; expect(0);
    missing_format = VK_FORMAT_UNDEFINED;
    properties.apiVersion = VK_API_VERSION_1_2; expect(0);
    properties.apiVersion = VK_API_VERSION_1_3;
    properties.deviceType = VK_PHYSICAL_DEVICE_TYPE_CPU; expect(0);
    properties.deviceType = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    properties.vendorID = 0x1002; expect(0); /* Samsung's driver id with a foreign vendor */
    properties.vendorID = 0x144d; driver_id = VK_DRIVER_ID_ARM_PROPRIETARY; expect(0);
    /* An imported RADV counts only when the APK opened it for the RADV row. */
    driver_id = VK_DRIVER_ID_MESA_RADV; expect(0);
    properties.vendorID = 0x1002; expect(0);
    putenv("FROSTPUNK_VULKAN_DRIVER=panvk"); expect(0);
    putenv("FROSTPUNK_VULKAN_DRIVER=radv"); expect(system);
    properties.vendorID = 0x144d; expect(system);
    properties.vendorID = 0x13b5; expect(0);
    properties.vendorID = 0x1002; properties.apiVersion = VK_API_VERSION_1_2; expect(0);
    properties.apiVersion = VK_API_VERSION_1_3;
    driver_id = VK_DRIVER_ID_AMD_PROPRIETARY; expect(0);
    driver_id = VK_DRIVER_ID_MESA_PANVK; properties.vendorID = 0x13b5; expect(0); /* PanVK needs its own row */
    system_below_13(system);
    puts("STARTUP_GPU PowerVR_ASTC Mali_ASTC Turnip_BC Xclipse_stock_ASTC_ETC2_BC RADV_row_only system_below_1.3_by_needs invalid_profiles_rejected PASS");
    return 0;
}
