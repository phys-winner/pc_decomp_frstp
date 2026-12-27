/* The launcher's driver check (the probe as tools/android_launcher.py patches it) and the game's start gate look at the
 * same made-up drivers: the check says startGate=ok exactly when the game would start. Built by test_start_gate.py. */
#define main startup_gpu_main
#include "startup_gpu_fixture.c"
#undef main
#include PROBE_SOURCE

static void VKAPI_CALL plain_properties(VkPhysicalDevice device, VkPhysicalDeviceProperties *out) {
    assert(device == (VkPhysicalDevice)2); *out = properties;
}
static PFN_vkVoidFunction VKAPI_CALL full(VkInstance instance, const char *name) {
    if (!strcmp(name, "vkGetPhysicalDeviceProperties")) return (PFN_vkVoidFunction)plain_properties;
    return provider(instance, name);
}
int main(void) {
    static const struct { uint32_t id, vendor; } drivers[] = {{9, 0x13b5}, {7, 0x1010}, {8, 0x5143}, {21, 0x144d}, {0, 0x5143}, {0, 0x144d},
        {0, 0x13b5}, {18, 0x5143}, {20, 0x13b5}, {3, 0x1002}, {25, 0x19e5}, {0, 0x19e5}, {13, 0x10005}};
    static const uint32_t versions[] = {VK_API_VERSION_1_0, VK_API_VERSION_1_1 + 128, VK_API_VERSION_1_2 + 231, VK_API_VERSION_1_3 + 128};
    static const uint32_t loaders[] = {VK_API_VERSION_1_1, VK_API_VERSION_1_3};
    static char report_text[16384];
    unsigned accepted = 0, refused_count = 0, below = 0;
    putenv("FROSTPUNK_VULKAN_DRIVER=system");
    for (unsigned d = 0; d < sizeof drivers / sizeof drivers[0]; ++d) for (unsigned v = 0; v < 4; ++v) for (unsigned l = 0; l < 2; ++l)
        for (unsigned need = 0; need < 6; ++need) for (unsigned t = 0; t < 8; ++t) for (unsigned x = 0; x < 3; ++x) {
            memset(&properties, 0, sizeof properties); memset(&features, 0, sizeof features);
            driver_id = drivers[d].id; properties.vendorID = drivers[d].vendor; properties.apiVersion = versions[v];
            properties.deviceType = x == 1 ? VK_PHYSICAL_DEVICE_TYPE_CPU : VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
            strcpy(properties.deviceName, "made-up GPU");
            compat_reset(); compat.loader = loaders[l];
            if (need == 1) compat.memory_model = 0;
            if (need == 2) compat.memory_extension = 0;
            if (need == 3) compat.draw_parameters = 0;
            if (need == 4) compat.swapchain = 0;
            if (need == 5) compat.queue = VK_QUEUE_GRAPHICS_BIT;
            features.textureCompressionBC = t & 1; features.textureCompressionASTC_LDR = t >> 1 & 1; features.textureCompressionETC2 = t >> 2;
            missing_format2 = VK_FORMAT_UNDEFINED; missing_format = x == 2 ? VK_FORMAT_B8G8R8A8_UNORM : VK_FORMAT_UNDEFINED;
            int game = frostpunk_startup_gpu_configure(provider, (void *)0x1234);
            port_report report = {report_text, sizeof report_text, 0};
            report_text[0] = 0;
            port_probe(full, "stock", 0, NULL, &report);
            int launcher = strstr(report_text, "stock.startGate=ok\n") != NULL;
            if (launcher != game || !strstr(report_text, "stock.startGate=")) {
                printf("driver %u vendor %x api %x need %u textures %u case %u: game %d\n%s", drivers[d].id, drivers[d].vendor, versions[v], need, t, x, game, report_text);
                return 1;
            }
            accepted += game; refused_count += !game; below += game && versions[v] < VK_API_VERSION_1_3;
            if (below && game && versions[v] < VK_API_VERSION_1_3 && !strstr(report_text, "stock.nativeCompat=1\n")) { puts("accepted below 1.3 without nativeCompat"); return 1; }
        }
    assert(accepted && refused_count && !below == !FP_SYSTEM_VULKAN_1_1);
    printf("START_GATE launcher and game agree: %u accepted (%u below Vulkan 1.3), %u refused PASS\n", accepted, below, refused_count);
    return 0;
}
