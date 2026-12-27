#define VK_NO_PROTOTYPES
#include "startup_gpu.h"
#include "bridge.h"
#include "driver.h"
#include "start_gate.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* The renderer failure policy (24 November 2026): a driver this gate refuses is the selected renderer's
 * failure to start. The record lets the launcher offer the next renderer; bootstrap.c then stops. */
#include "../launcher-base/native/replacements/renderer_failure.h"

static int gpu_refused(const char *reason) {
    fprintf(stderr,"GPU_STOP %s\n",reason);
    int recorded=port_renderer_failed(reason,0);
    fprintf(stderr,"GPU_RENDERER_FAILURE kind=start recorded=%d\n",recorded);
    return 0;
}

int frostpunk_startup_gpu_init(const char *runtime_dir,const char *driver_dir) {
    char error[512]={0},reason[600];
    PFN_vkGetInstanceProcAddr get=frostpunk_gpu_open(runtime_dir,driver_dir,error,sizeof(error));
    if (!get) { snprintf(reason,sizeof(reason),"Vulkan driver: %s",error); return gpu_refused(reason); }
    return frostpunk_startup_gpu_configure(get,NULL);
}

int frostpunk_startup_gpu_configure(PFN_vkGetInstanceProcAddr get,void *native_window) {
    if (!get) return gpu_refused("Vulkan driver: no vkGetInstanceProcAddr");
    char reason[640];
    PFN_vkCreateInstance create=(PFN_vkCreateInstance)get(VK_NULL_HANDLE,"vkCreateInstance");
    if (!create) return gpu_refused("Vulkan driver: vkCreateInstance missing");
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.pApplicationName="Frostpunk AOT native startup",.apiVersion=VK_API_VERSION_1_3};
    VkInstanceCreateInfo info={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app};
    VkInstance instance=VK_NULL_HANDLE;
    VkResult result=create(&info,NULL,&instance);
    if (result!=VK_SUCCESS) { snprintf(reason,sizeof(reason),"vkCreateInstance (Vulkan 1.3): %d",result); return gpu_refused(reason); }
#define LOAD(type,name) type name=(type)get(instance,#name)
    LOAD(PFN_vkDestroyInstance,vkDestroyInstance);
    LOAD(PFN_vkEnumeratePhysicalDevices,vkEnumeratePhysicalDevices);
    LOAD(PFN_vkGetPhysicalDeviceProperties2,vkGetPhysicalDeviceProperties2);
    LOAD(PFN_vkGetPhysicalDeviceFeatures,vkGetPhysicalDeviceFeatures);
    LOAD(PFN_vkGetPhysicalDeviceFormatProperties,vkGetPhysicalDeviceFormatProperties);
#undef LOAD
    if (!vkDestroyInstance || !vkEnumeratePhysicalDevices || !vkGetPhysicalDeviceProperties2 || !vkGetPhysicalDeviceFeatures || !vkGetPhysicalDeviceFormatProperties) {
        if (vkDestroyInstance) vkDestroyInstance(instance,NULL);
        return gpu_refused("Vulkan driver: missing physical-device query functions");
    }
    uint32_t count=0;
    result=vkEnumeratePhysicalDevices(instance,&count,NULL);
    if (result!=VK_SUCCESS || count!=1) {
        vkDestroyInstance(instance,NULL);
        snprintf(reason,sizeof(reason),"vkEnumeratePhysicalDevices: result=%d, %u GPUs (one expected)",result,count);
        return gpu_refused(reason);
    }
    VkPhysicalDevice device=VK_NULL_HANDLE;
    result=vkEnumeratePhysicalDevices(instance,&count,&device);
    if (result!=VK_SUCCESS || count!=1) {
        vkDestroyInstance(instance,NULL);
        snprintf(reason,sizeof(reason),"vkEnumeratePhysicalDevices changed: result=%d",result);
        return gpu_refused(reason);
    }
    /* Which drivers may start, and why: android/gpu/start_gate.h, which the launcher's driver check shares. Qualcomm's
     * own driver is judged like any other system driver since 24 November 2026. */
    FpStartGate gate;
#ifdef FP_GPU_SYSTEM
    int valid=fp_start_gate(get,instance,device,vkGetPhysicalDeviceProperties2,vkGetPhysicalDeviceFeatures,
        vkGetPhysicalDeviceFormatProperties,getenv("FROSTPUNK_VULKAN_DRIVER"),0,&gate);
#else
    int valid=fp_start_gate(get,instance,device,vkGetPhysicalDeviceProperties2,vkGetPhysicalDeviceFeatures,
        vkGetPhysicalDeviceFormatProperties,"turnip",1,&gate);
#endif
    const uint32_t api=gate.properties.apiVersion;
    fprintf(stderr,"GPU_%s device=%s driver_id=%u api=%u BC=%u ASTC=%u native_aarch64=1 wine_box64=0 offscreen=%d\n",
        valid?"READY":"STOP",gate.properties.deviceName,gate.driver_id,api,gate.features.textureCompressionBC,gate.features.textureCompressionASTC_LDR,native_window==NULL);
    if (gate.compat) fprintf(stderr,"GPU_COMPAT Vulkan %u.%u.%u system driver: the renderer's Vulkan 1.1 profile\n",(api>>22)&0x7fu,(api>>12)&0x3ffu,api&0xfffu);
    vkDestroyInstance(instance,NULL);
    if (!valid) {
        char why[330];
        if (!strcmp(gate.result,FP_GATE_SOFTWARE)) snprintf(why,sizeof(why),"it is a software renderer");
        else if (!strcmp(gate.result,FP_GATE_DRIVER)) snprintf(why,sizeof(why),"the port does not support this driver (vendor 0x%04x)",gate.properties.vendorID);
        else if (!strcmp(gate.result,FP_GATE_BGRA)) snprintf(why,sizeof(why),"it cannot sample B8G8R8A8");
        else if (!strcmp(gate.result,FP_GATE_TEXTURES)) snprintf(why,sizeof(why),"it samples none of the texture formats the port can use with it (BC, ASTC, ETC2)");
        else snprintf(why,sizeof(why),"it lacks %s",gate.missing);
        snprintf(reason,sizeof(reason),"%.120s (driver id %u, Vulkan %u.%u.%u, BC %u, ASTC %u) cannot run the game: %s",gate.properties.deviceName,
            gate.driver_id,(api>>22)&0x7fu,(api>>12)&0x3ffu,api&0xfffu,
            gate.features.textureCompressionBC,gate.features.textureCompressionASTC_LDR,why);
        fprintf(stderr,"GPU_REFUSED %s\n",reason);
        port_renderer_failed(reason,0);
        return 0;
    }
    win64_d3d11_configure(get,native_window);
    return 1;
}
