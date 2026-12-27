#ifndef FROSTPUNK_START_GATE_H
#define FROSTPUNK_START_GATE_H
/* The check a Vulkan driver passes before the game starts (startup_gpu.c). The launcher's driver check runs the same
 * code on the system driver (tools/android_launcher.py), so it never offers one the game then refuses. C only.
 * Include <vulkan/vulkan.h> before this file. */
#include "compat_needs.h"

/* Also the keys of the launcher's texts (android/launcher-compatibility-localization.json). */
#define FP_GATE_OK "ok"
#define FP_GATE_SOFTWARE "software"
#define FP_GATE_DRIVER "driver"
#define FP_GATE_FEATURES "features"
#define FP_GATE_BGRA "bgra"
#define FP_GATE_TEXTURES "no_texture_format"

typedef struct {
    VkPhysicalDeviceProperties properties;
    VkPhysicalDeviceFeatures features;
    VkDriverId driver_id;
    int compat;             /* accepted below Vulkan 1.3 for the renderer's 1.1 profile */
    const char *result;     /* FP_GATE_* */
    char missing[256];      /* what FP_GATE_FEATURES lacks */
} FpStartGate;

static inline int fp_gate_sampled(PFN_vkGetPhysicalDeviceFormatProperties get, VkPhysicalDevice device, VkFormat format) {
    VkFormatProperties p;
    memset(&p, 0, sizeof p);
    get(device, format, &p);
    return (p.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;
}

/* `row` is the driver the APK opened ("turnip", "panvk", "radv"; "system" or NULL for Android's own). `turnip_only`
 * is the build without the system provider. */
static inline int fp_start_gate(PFN_vkGetInstanceProcAddr get, VkInstance instance, VkPhysicalDevice device,
                                PFN_vkGetPhysicalDeviceProperties2 properties2, PFN_vkGetPhysicalDeviceFeatures features,
                                PFN_vkGetPhysicalDeviceFormatProperties formats, const char *row, int turnip_only, FpStartGate *g) {
    memset(g, 0, sizeof *g);
    VkPhysicalDeviceDriverProperties driver;
    VkPhysicalDeviceProperties2 properties;
    memset(&driver, 0, sizeof driver); memset(&properties, 0, sizeof properties);
    driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties.pNext = &driver;
    properties2(device, &properties);
    features(device, &g->features);
    g->properties = properties.properties;
    g->driver_id = driver.driverID;
    const VkDriverId id = driver.driverID;
    const uint32_t vendor = g->properties.vendorID, api = g->properties.apiVersion;
    const int turnip = id == VK_DRIVER_ID_MESA_TURNIP;
    const int panvk = !turnip_only && id == VK_DRIVER_ID_MESA_PANVK && vendor == 0x13b5 && row && !strcmp(row, "panvk");
    /* RADV reports AMD's vendor id, or Samsung's from a patched build, and counts only when opened for its own row. */
    const int radv = !turnip_only && id == VK_DRIVER_ID_MESA_RADV && (vendor == 0x1002 || vendor == 0x144d) && row && !strcmp(row, "radv");
    /* Below Vulkan 1.2 a driver may lack VK_KHR_driver_properties and leave the id at 0: then the vendor decides. */
    const int own_row = !row || (strcmp(row, "turnip") && strcmp(row, "panvk") && strcmp(row, "radv"));
    const int unnamed = !id && api < VK_API_VERSION_1_2 && own_row;
    const int arm = vendor == 0x13b5 && (id == VK_DRIVER_ID_ARM_PROPRIETARY || unnamed);
    const int powervr = vendor == 0x1010 && (id == VK_DRIVER_ID_IMAGINATION_PROPRIETARY || unnamed);
    const int qualcomm = vendor == 0x5143 && (id == VK_DRIVER_ID_QUALCOMM_PROPRIETARY || unnamed);
    const int samsung = vendor == 0x144d && (id == VK_DRIVER_ID_SAMSUNG_PROPRIETARY || unnamed);
    const int system = !turnip_only && (arm || powervr || qualcomm || samsung);
    g->result = FP_GATE_OK;
    if (g->properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) { g->result = FP_GATE_SOFTWARE; return 0; }
    if (!turnip && !panvk && !radv && !system) { g->result = FP_GATE_DRIVER; return 0; }
    if (api < VK_API_VERSION_1_3) {
        /* Android's own driver may have less: the renderer then uses its Vulkan 1.1 profile. */
        FpCompatFacts facts;
        if (!system || !FP_SYSTEM_VULKAN_1_1) snprintf(g->missing, sizeof g->missing, "Vulkan 1.3");
        else {
            fp_compat_query(get, instance, device, api, &facts);
            g->compat = !fp_compat_missing(&facts, g->missing, sizeof g->missing);
        }
        if (!g->compat) { g->result = FP_GATE_FEATURES; return 0; }
    }
    /* The game's own textures are BC. The launcher converts them to ASTC or ETC2 before the start where the driver has
     * no BC; Turnip always reads the originals. Mali and PowerVR convert to ASTC. */
    const int bc = g->features.textureCompressionBC && fp_gate_sampled(formats, device, VK_FORMAT_BC1_RGBA_UNORM_BLOCK) &&
        fp_gate_sampled(formats, device, VK_FORMAT_BC3_UNORM_BLOCK);
    const int astc = g->features.textureCompressionASTC_LDR && fp_gate_sampled(formats, device, VK_FORMAT_ASTC_4x4_UNORM_BLOCK);
    const int etc2 = g->features.textureCompressionETC2 && fp_gate_sampled(formats, device, VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK);
    if (!turnip && !fp_gate_sampled(formats, device, VK_FORMAT_B8G8R8A8_UNORM)) { g->result = FP_GATE_BGRA; return 0; }
    if (!(turnip ? bc : arm || powervr || panvk ? astc : bc || astc || etc2)) { g->result = FP_GATE_TEXTURES; return 0; }
    return 1;
}
#endif
