"""Exercise the actual Gpu::init negotiation prefix with host Vulkan stubs; no device I/O."""
from pathlib import Path
import subprocess

import build_rdvk
import build_shaderlib

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/relay-1129b/w3fix-contract'


def function(source, signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


PRELUDE = r'''
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "vk.h"
#include "compat_needs.h"
namespace rdvk {
Vk vk;
static uint32_t loader_version, physical_version, requested;
static unsigned creates, core_reset_loads, ext_reset_loads, destroyed_instances;
static bool memory_feature = true, query_feature = true;
static std::string loader_cap, device_cap, hide_ext;
static std::vector<std::string> advertised, enabled;
static std::vector<std::string> logs;
static void log(const char* fmt, ...) { logs.emplace_back(fmt); }
static std::string property(const char* key) {
    if (!strcmp(key,"debug.fp.rdvk_loader_cap")) return loader_cap;
    if (!strcmp(key,"debug.fp.rdvk_device_cap")) return device_cap;
    if (!strcmp(key,"debug.fp.rdvk_hide_ext")) return hide_ext;
    return "";
}
static const char* vk_result(VkResult) { return "stub"; }
static void vk_check(VkResult r, const char*) { assert(r == VK_SUCCESS); }
static bool burst_armed, burst_trace_requested, burst_debug_utils;
static void burst_messenger_create(VkInstance) {}
static void burst_messenger_destroy(VkInstance) {}
static void burst_trace_poll() {}
struct FpNativeScope { explicit FpNativeScope(const char*) {} };
static char renderer_start_context[2048];
static void renderer_context_startup() {}
static bool hidden_extension(const std::string&, const char*);
static bool extension(const char* name) {
    return std::find(advertised.begin(),advertised.end(),name)!=advertised.end() && !hidden_extension(hide_ext,name);
}
static bool device_enabled(const char* name) {
    return std::find(enabled.begin(),enabled.end(),name)!=enabled.end();
}
static void dummy() {}
static VKAPI_ATTR VkResult VKAPI_CALL enumerate_version(uint32_t* out) { *out=loader_version;return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL create_instance(const VkInstanceCreateInfo* i,const VkAllocationCallbacks*,VkInstance* out) {
    requested=i->pApplicationInfo->apiVersion;*out=(VkInstance)uintptr_t(1);return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL destroy_instance(VkInstance,const VkAllocationCallbacks*) { ++destroyed_instances; }
static VKAPI_ATTR VkResult VKAPI_CALL enumerate_devices(VkInstance,uint32_t* count,VkPhysicalDevice* out) {
    *count=1;if(out)*out=(VkPhysicalDevice)uintptr_t(2);return VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL enumerate_extensions(VkPhysicalDevice,const char*,uint32_t* count,VkExtensionProperties* out) {
    *count=uint32_t(advertised.size());
    if(out)for(size_t n=0;n<advertised.size();++n){out[n]={};strcpy(out[n].extensionName,advertised[n].c_str());}
    return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL properties(VkPhysicalDevice,VkPhysicalDeviceProperties* p) {
    *p={};p->apiVersion=physical_version;p->vendorID=0x13b5;strcpy(p->deviceName,"stub");
}
static VKAPI_ATTR void VKAPI_CALL properties2(VkPhysicalDevice p,VkPhysicalDeviceProperties2* out) {
    properties(p,&out->properties);
    for(auto* node=(VkBaseOutStructure*)out->pNext;node;node=node->pNext) {
        if(node->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PUSH_DESCRIPTOR_PROPERTIES_KHR) {
            assert(extension("VK_KHR_push_descriptor"));
            ((VkPhysicalDevicePushDescriptorPropertiesKHR*)node)->maxPushDescriptors=32;
        } else if(node->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES) {
            assert(requested>=VK_API_VERSION_1_2||extension("VK_KHR_driver_properties"));
        } else assert(false);
    }
}
static VKAPI_ATTR void VKAPI_CALL features(VkPhysicalDevice,VkPhysicalDeviceFeatures2* out) {
    out->features={};
    for(auto* n=(VkBaseOutStructure*)out->pNext;n;n=n->pNext) {
        switch(n->sType) {
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES:
            assert(requested>=VK_API_VERSION_1_2);
            ((VkPhysicalDeviceVulkan11Features*)n)->shaderDrawParameters=VK_TRUE;break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES: {
            assert(requested>=VK_API_VERSION_1_2);
            auto* f=(VkPhysicalDeviceVulkan12Features*)n;
            f->vulkanMemoryModel=memory_feature;f->hostQueryReset=query_feature;f->samplerMirrorClampToEdge=VK_TRUE;break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES: {
            assert(requested>=VK_API_VERSION_1_3);
            auto* f=(VkPhysicalDeviceVulkan13Features*)n;f->dynamicRendering=f->synchronization2=VK_TRUE;break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES:
            ((VkPhysicalDeviceShaderDrawParametersFeatures*)n)->shaderDrawParameters=VK_TRUE;break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES:
            assert(requested>=VK_API_VERSION_1_2||extension("VK_KHR_vulkan_memory_model"));
            ((VkPhysicalDeviceVulkanMemoryModelFeatures*)n)->vulkanMemoryModel=memory_feature;break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_QUERY_RESET_FEATURES:
            assert(requested>=VK_API_VERSION_1_2||extension("VK_EXT_host_query_reset"));
            ((VkPhysicalDeviceHostQueryResetFeatures*)n)->hostQueryReset=query_feature;break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT:
            assert(extension("VK_EXT_depth_clip_enable"));
            ((VkPhysicalDeviceDepthClipEnableFeaturesEXT*)n)->depthClipEnable=VK_TRUE;break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT:
            assert(extension("VK_EXT_robustness2"));
            ((VkPhysicalDeviceRobustness2FeaturesEXT*)n)->nullDescriptor=VK_TRUE;break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT:
            assert(extension("VK_EXT_extended_dynamic_state3"));break;
        default: assert(false);
        }
    }
}
static VKAPI_ATTR void VKAPI_CALL queue_properties(VkPhysicalDevice,uint32_t* count,VkQueueFamilyProperties* out) {
    *count=1;if(out){*out={};out->queueFlags=VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT;}
}
static VKAPI_ATTR VkResult VKAPI_CALL create_device(VkPhysicalDevice,const VkDeviceCreateInfo* i,const VkAllocationCallbacks*,VkDevice* out) {
    ++creates;enabled.clear();
    for(unsigned j=0;j<i->enabledExtensionCount;++j){assert(extension(i->ppEnabledExtensionNames[j]));enabled.emplace_back(i->ppEnabledExtensionNames[j]);}
    bool memory=false,draw=false,query=false;
    auto* root=(const VkPhysicalDeviceFeatures2*)i->pNext;
    for(auto* n=(const VkBaseInStructure*)root->pNext;n;n=n->pNext) {
        switch(n->sType) {
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES:
            assert(requested>=VK_API_VERSION_1_2);draw=((const VkPhysicalDeviceVulkan11Features*)n)->shaderDrawParameters;break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES: {
            assert(requested>=VK_API_VERSION_1_2);auto* f=(const VkPhysicalDeviceVulkan12Features*)n;
            memory=f->vulkanMemoryModel;query=f->hostQueryReset;assert(f->samplerMirrorClampToEdge);break;
        }
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES: assert(requested>=VK_API_VERSION_1_3);break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES:
            draw=((const VkPhysicalDeviceShaderDrawParametersFeatures*)n)->shaderDrawParameters;break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES:
            assert(device_enabled("VK_KHR_vulkan_memory_model"));memory=((const VkPhysicalDeviceVulkanMemoryModelFeatures*)n)->vulkanMemoryModel;break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_QUERY_RESET_FEATURES:
            assert(device_enabled("VK_EXT_host_query_reset"));query=((const VkPhysicalDeviceHostQueryResetFeatures*)n)->hostQueryReset;break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT: assert(device_enabled("VK_EXT_depth_clip_enable"));break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT: assert(device_enabled("VK_EXT_robustness2"));break;
        case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT: assert(device_enabled("VK_EXT_extended_dynamic_state3"));break;
        default: assert(false);
        }
    }
    assert(memory&&draw);assert(query==(query_feature&&(requested>=VK_API_VERSION_1_2||device_enabled("VK_EXT_host_query_reset"))));
    *out=(VkDevice)uintptr_t(3);return VK_SUCCESS;
}
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL device_proc(VkDevice,const char* name) {
    if(!strcmp(name,"vkResetQueryPool")){assert(requested>=VK_API_VERSION_1_2);++core_reset_loads;}
    if(!strcmp(name,"vkResetQueryPoolEXT")){assert(requested<VK_API_VERSION_1_2&&device_enabled("VK_EXT_host_query_reset"));++ext_reset_loads;}
    return &dummy;
}
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL instance_proc(VkInstance,const char* name) {
#define PROC(symbol, impl) if(!strcmp(name,#symbol)) return reinterpret_cast<PFN_vkVoidFunction>(&impl)
    PROC(vkEnumerateInstanceVersion,enumerate_version);PROC(vkCreateInstance,create_instance);
    PROC(vkDestroyInstance,destroy_instance);PROC(vkEnumeratePhysicalDevices,enumerate_devices);
    PROC(vkEnumerateDeviceExtensionProperties,enumerate_extensions);
    PROC(vkGetPhysicalDeviceProperties,properties);PROC(vkGetPhysicalDeviceProperties2,properties2);
    PROC(vkGetPhysicalDeviceFeatures2,features);PROC(vkGetPhysicalDeviceQueueFamilyProperties,queue_properties);
    PROC(vkCreateDevice,create_device);PROC(vkGetDeviceProcAddr,device_proc);
#undef PROC
    return &dummy;
}
struct Host { void* vk_get_instance_proc_addr() {return reinterpret_cast<void*>(&instance_proc);} } host_object;
static Host* host=&host_object;
'''

MAIN = r'''
}
int main(int argc,char** argv) {
    using namespace rdvk;
    assert(argc==2);std::string mode=argv[1];
    loader_version=physical_version=VK_API_VERSION_1_3;
    advertised={"VK_KHR_swapchain","VK_KHR_vulkan_memory_model","VK_EXT_host_query_reset",
                "VK_KHR_image_format_list","VK_KHR_sampler_mirror_clamp_to_edge"};
    if(mode=="huawei") {loader_version=VK_API_VERSION_1_1;physical_version=VK_MAKE_API_VERSION(0,1,2,231);}
    if(mode=="old-device") physical_version=VK_API_VERSION_1_1;
    if(mode=="forced-huawei") {loader_cap="11";device_cap="12";}
    if(mode=="cap12") {loader_cap="12";device_cap="11";}
    if(mode=="invalid-caps") {loader_cap="garbage";device_cap="13";}
    if(mode=="missing-memory"||mode=="no-memory-feature"||mode=="missing-optionals"||mode=="no-query-feature") loader_cap="11";
    if(mode=="missing-memory") hide_ext="VK_KHR_vulkan_memory_model";
    if(mode=="no-memory-feature") memory_feature=false;
    if(mode=="no-query-feature") query_feature=false;
    if(mode=="missing-optionals") hide_ext=" VK_EXT_host_query_reset, VK_KHR_image_format_list ,VK_KHR_sampler_mirror_clamp_to_edge,,";
    if(mode=="modern-optionals") {
        advertised.insert(advertised.end(),{"VK_EXT_depth_clip_enable","VK_EXT_robustness2","VK_EXT_extended_dynamic_state3","VK_KHR_push_descriptor","VK_KHR_driver_properties"});
    }
    if(mode=="hide-modern-optionals") {
        advertised.insert(advertised.end(),{"VK_EXT_depth_clip_enable","VK_EXT_robustness2","VK_EXT_extended_dynamic_state3","VK_KHR_push_descriptor"});
        hide_ext="VK_EXT_depth_clip_enable,VK_EXT_robustness2,VK_EXT_extended_dynamic_state3,VK_KHR_push_descriptor";
    }
    Gpu gpu;bool ok=gpu.init();
    if(mode=="missing-memory"||mode=="no-memory-feature") {
        assert(!ok&&!creates&&!logs.empty());
        assert(logs.back().find("RDVK_GPU missing required features")!=std::string::npos);
    }
    else {
        assert(ok&&creates==1);
        bool compat=mode!="modern"&&mode!="modern-optionals"&&mode!="hide-modern-optionals"&&mode!="invalid-caps";
        assert(gpu.caps.compat==compat);
        assert(requested==(compat?VK_API_VERSION_1_1:VK_API_VERSION_1_3));
        assert(gpu.caps.requested_api==requested);
        bool query=mode!="missing-optionals"&&query_feature;
        assert(gpu.caps.host_query_reset==query);
        assert(ext_reset_loads==(compat&&query?1u:0u));assert(core_reset_loads==(!compat&&query?1u:0u));
        assert(gpu.caps.image_format_list==(mode!="missing-optionals"));
        assert(gpu.caps.sampler_mirror_clamp==(mode!="missing-optionals"));
        if(compat)assert(device_enabled("VK_KHR_vulkan_memory_model"));
        if(mode=="old-device")assert(destroyed_instances==1);
        if(mode=="forced-huawei")assert(gpu.caps.api==VK_API_VERSION_1_2);
        if(mode=="cap12")assert(gpu.caps.api==VK_API_VERSION_1_1);
    }
    assert(capped_api(VK_API_VERSION_1_1,"12")==VK_API_VERSION_1_1);
    assert(!hidden_extension("VK_EXT_host_query_reset_extra","VK_EXT_host_query_reset"));
    puts(("PASS "+mode).c_str());
}
'''


def fallback_fixture(source):
    objects = (ROOT / 'android/vulkan/lib/objects.cpp').read_text()
    present = (ROOT / 'android/vulkan/lib/present.cpp').read_text()
    image = objects[objects.index('    VkFormat view_formats[8];'):objects.index('    if (t->cube &&')]
    return r'''
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <set>
#include <string>
#include <vulkan/vulkan.h>
static std::string memstats;
static unsigned messages=0;
static std::set<std::string> seen;
static std::string property(const char* name) {assert(!strcmp(name,"debug.fp.rdvk_memstats"));return memstats;}
static void log(const char*,...) {++messages;}
static bool first_time(const char* key) {return seen.insert(key).second;}
struct {struct {unsigned vendor=0;bool sampler_mirror_clamp=false,compat=false,image_format_list=false;} caps;} gpu;
static int fsr_mode;
static int get_mode() {return fsr_mode;}
static void* dlsym(void*,const char*) {return reinterpret_cast<void*>(&get_mode);}
#define RTLD_DEFAULT nullptr
''' + function(source, 'bool memory_stats_enabled(') + '\n' + function(objects, 'VkSamplerAddressMode address_of(') + '\n' + function(present, 'int upscaler_mode(') + r'''
static unsigned format_count=2;
static uint32_t view_format_list(unsigned,VkFormat,VkFormat* out) {
    out[0]=VK_FORMAT_R8G8B8A8_UNORM;out[1]=VK_FORMAT_R8G8B8A8_SRGB;return format_count;
}
static void check_image(bool lists,unsigned count) {
    gpu.caps.image_format_list=lists;format_count=count;
    struct Texture {unsigned dxgi=28;VkFormat vk_format=VK_FORMAT_R8G8B8A8_UNORM;VkImageAspectFlags aspect=VK_IMAGE_ASPECT_COLOR_BIT;} texture;
    auto* t=&texture;VkFormat extra_view=VK_FORMAT_UNDEFINED;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
''' + image + r'''
    assert(bool(info.flags&VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT)==(count>1));
    assert(bool(info.pNext)==(count>1&&lists));
    if(info.pNext)assert(format_list.viewFormatCount==count&&format_list.pViewFormats[1]==VK_FORMAT_R8G8B8A8_SRGB);
}
int main(int argc,char** argv) {
    assert(argc==3);memstats=std::string(argv[1])=="unset"?"":argv[1];
    gpu.caps.vendor=std::string(argv[2])=="mali"?0x13b5:0x5143;
    assert(memory_stats_enabled()==(memstats=="1"));
    check_image(false,2);check_image(true,2);check_image(false,1);check_image(true,1);
    assert(address_of(5)==VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT);
    assert(address_of(5)==VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT&&messages==1);
    gpu.caps.sampler_mirror_clamp=true;
    assert(address_of(5)==VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE&&messages==1);
    assert(address_of(1)==VK_SAMPLER_ADDRESS_MODE_REPEAT);
    assert(address_of(2)==VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT);
    assert(address_of(3)==VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    gpu.caps.compat=true;fsr_mode=0;assert(upscaler_mode()==0&&messages==1);
    fsr_mode=1;assert(upscaler_mode()==1&&messages==2);assert(upscaler_mode()==1&&messages==2);
    fsr_mode=2;assert(upscaler_mode()==1&&messages==2);
    fsr_mode=3;assert(upscaler_mode()==1&&messages==2);
    gpu.caps.compat=false;fsr_mode=0;assert(upscaler_mode()==0);
    fsr_mode=1;assert(upscaler_mode()==1);
    fsr_mode=3;assert(upscaler_mode()==3&&messages==2);
    fsr_mode=4;assert(upscaler_mode()==0);
    puts("PASS memory opt-in, mutable image lists, sampler and FSR/SGSR fallbacks/log-once");
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    source = (ROOT / 'android/vulkan/lib/device.cpp').read_text()
    header = (ROOT / 'android/vulkan/lib/device.h').read_text()
    features = header[header.index('enum : uint32_t {'):header.index('class Gpu {')]
    negotiation = source[source.index('bool Gpu::init()'):source.index('    burst_install();')]
    fixture = OUT / 'contract.cpp'
    fixture.write_text(PRELUDE + features + r'''
class Gpu { public:
    bool init();bool trace_submissions_=false;
    VkInstance instance={};VkPhysicalDevice physical={};VkDevice device={};uint32_t family=0;Features caps;
};
''' + function(source, 'static bool has_extension(') + '\n'
        + function(source, 'static uint32_t capped_api(') + '\n'
        + function(source, 'static bool hidden_extension(') + '\n'
        + negotiation + '\nreturn true;\n}\n' + MAIN)
    exe = OUT / 'contract.exe'
    commands = [[build_shaderlib.zig(), 'c++', '-target', 'x86_64-windows-gnu', '-std=c++17', '-O0',
                 '-DVK_NO_PROTOTYPES', '-DVK_USE_PLATFORM_ANDROID_KHR',
                 *['-I' + str(p) for p in build_rdvk.lib_includes()], fixture, '-o', exe]]
    commands += [[exe, mode] for mode in ['huawei', 'old-device', 'modern', 'forced-huawei', 'cap12',
                 'invalid-caps', 'missing-memory', 'no-memory-feature', 'missing-optionals',
                 'no-query-feature', 'modern-optionals', 'hide-modern-optionals']]
    fallback = OUT / 'fallbacks.cpp'
    fallback.write_text(fallback_fixture(source))
    fallback_exe = OUT / 'fallbacks.exe'
    commands.append([build_shaderlib.zig(), 'c++', '-target', 'x86_64-windows-gnu', '-std=c++17', '-O0',
                     '-DVK_NO_PROTOTYPES', *['-I' + str(p) for p in build_rdvk.lib_includes()], fallback, '-o', fallback_exe])
    commands += [[fallback_exe, value, vendor] for vendor in ['mali', 'qualcomm']
                 for value in ['unset', '0', '1', 'true', '2']]
    output = []
    for command in commands:
        result = subprocess.run(list(map(str, command)), capture_output=True, text=True)
        output.append(subprocess.list2cmdline(list(map(str, command))) + '\n' + result.stdout + result.stderr)
        (OUT / 'results.txt').write_text('\n'.join(output))
        if result.returncode:
            raise RuntimeError(output[-1])
        print(result.stdout, end='')
    print('PASS: 12 actual Gpu::init negotiation scenarios; requested API, extension chains and reset dispatch')
    print('PASS: 10 memory-property/vendor scenarios plus actual image/sampler/FSR fallback code')


if __name__ == '__main__':
    main()
