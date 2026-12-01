/* Included only by device.cpp. A .h so build_rdvk's header digest tracks diagnostic changes.
 * Opt-in API/private-driver diagnostics. No dispatch wrappers on an unarmed launch. */
bool burst_trace_requested=false;
namespace {
bool burst_armed=false,burst_debug_utils=false;
std::atomic<unsigned> burst_mode{0};
std::atomic<uint64_t> burst_sequence{0},burst_private_bytes{0};
VkDebugUtilsMessengerEXT burst_messenger=VK_NULL_HANDLE;
PFN_vkDestroyDebugUtilsMessengerEXT burst_destroy_messenger=nullptr;
struct BurstScope;
thread_local BurstScope* burst_current=nullptr;
struct BurstScope {
    const char* api;uint64_t id,bind=0,unbind=0;BurstScope* previous;
    explicit BurstScope(const char* name):api(name),id(++burst_sequence),previous(burst_current){burst_current=this;}
    ~BurstScope(){
        if(bind>=(16ull<<20)||unbind>=(16ull<<20))log("RDVK_BURST api=%s phase=private_total id=%llu t_ns=%llu bind_kb=%llu unbind_kb=%llu",api,
            (unsigned long long)id,(unsigned long long)mono_ns(),(unsigned long long)(bind>>10),(unsigned long long)(unbind>>10));
        burst_current=previous;
    }
};
bool burst_small_event() {
    if(burst_mode.load()==2)return true;
    static std::mutex mutex;static uint64_t second=0;static unsigned count=0,dropped=0;
    std::lock_guard lock(mutex);uint64_t now=mono_ns()/1000000000;
    if(now!=second){if(dropped)log("RDVK_BURST_DROPPED second=%llu small_events=%u",(unsigned long long)second,dropped);second=now;count=0;dropped=0;}
    if(count++<512)return true;++dropped;return false;
}
VKAPI_ATTR VkBool32 VKAPI_CALL burst_address_callback(VkDebugUtilsMessageSeverityFlagBitsEXT,
    VkDebugUtilsMessageTypeFlagsEXT,const VkDebugUtilsMessengerCallbackDataEXT* data,void*) {
    if(!burst_mode.load(std::memory_order_relaxed)||!data)return VK_FALSE;
    const auto* p=reinterpret_cast<const VkBaseInStructure*>(data->pNext);
    while(p&&p->sType!=VK_STRUCTURE_TYPE_DEVICE_ADDRESS_BINDING_CALLBACK_DATA_EXT)p=p->pNext;
    if(!p)return VK_FALSE;
    const auto* b=reinterpret_cast<const VkDeviceAddressBindingCallbackDataEXT*>(p);
    unsigned type=data->objectCount&&data->pObjects?unsigned(data->pObjects[0].objectType):0;
    // PanVK priv_bo reports its device object. Image/memory aliases are separate events.
    bool private_bo=type==VK_OBJECT_TYPE_DEVICE;
    if(private_bo){if(b->bindingType==VK_DEVICE_ADDRESS_BINDING_TYPE_BIND_EXT){
            uint64_t old=burst_private_bytes.fetch_add(b->size);
            if((old>>24)!=((old+b->size)>>24))log("RDVK_DRIVER_PROGRESS t_ns=%llu api=%s id=%llu bind_total_kb=%llu",(unsigned long long)mono_ns(),
                burst_current?burst_current->api:"driver_async",(unsigned long long)(burst_current?burst_current->id:0),(unsigned long long)((old+b->size)>>10));
            if(burst_current)burst_current->bind+=b->size;}
        else if(burst_current)burst_current->unbind+=b->size;}
    if(b->size>=(16ull<<20))log("RDVK_DRIVER_BIND t_ns=%llu api=%s id=%llu action=%s base=%llx kb=%llu object_type=%u flags=0x%x private_candidate=%d",
        (unsigned long long)mono_ns(),burst_current?burst_current->api:"driver_async",(unsigned long long)(burst_current?burst_current->id:0),
        b->bindingType==VK_DEVICE_ADDRESS_BINDING_TYPE_BIND_EXT?"bind":"unbind",(unsigned long long)b->baseAddress,
        (unsigned long long)(b->size>>10),type,b->flags,int(private_bo));
    return VK_FALSE;
}
void burst_messenger_create(VkInstance instance) {
    if(!burst_debug_utils)return;
    auto create=reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vk.vkGetInstanceProcAddr(instance,"vkCreateDebugUtilsMessengerEXT"));
    burst_destroy_messenger=reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vk.vkGetInstanceProcAddr(instance,"vkDestroyDebugUtilsMessengerEXT"));
    if(!create||!burst_destroy_messenger)return;
    VkDebugUtilsMessengerCreateInfoEXT info{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    info.messageSeverity=VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT;
    info.messageType=VK_DEBUG_UTILS_MESSAGE_TYPE_DEVICE_ADDRESS_BINDING_BIT_EXT;info.pfnUserCallback=burst_address_callback;
    VkResult r=create(instance,&info,nullptr,&burst_messenger);
    log("RDVK_BURST_CONFIG messenger=%d result=%d",int(burst_messenger!=VK_NULL_HANDLE),int(r));
}
void burst_messenger_destroy(VkInstance instance) {
    if(burst_messenger&&burst_destroy_messenger)burst_destroy_messenger(instance,burst_messenger,nullptr);
    burst_messenger=VK_NULL_HANDLE;
}
PFN_vkAllocateMemory burst_real_allocate=nullptr;
PFN_vkCreateImage burst_real_image=nullptr;
PFN_vkCreateGraphicsPipelines burst_real_graphics=nullptr;
PFN_vkCreateComputePipelines burst_real_compute=nullptr;
PFN_vkEndCommandBuffer burst_real_end=nullptr;
PFN_vkQueueSubmit burst_real_submit=nullptr;
PFN_vkCmdDraw burst_real_draw=nullptr;
PFN_vkCmdDrawIndexed burst_real_indexed=nullptr;
PFN_vkCmdDispatch burst_real_dispatch=nullptr;
PFN_vkBindImageMemory burst_real_bind_image=nullptr;
PFN_vkAllocateDescriptorSets burst_real_sets=nullptr;
PFN_vkCreateDescriptorPool burst_real_pool=nullptr;
PFN_vkCmdCopyBufferToImage burst_real_copy_image=nullptr;
PFN_vkDestroyCommandPool burst_real_destroy_command=nullptr;
PFN_vkResetCommandPool burst_real_reset_command=nullptr;
thread_local char burst_stages[5][48]={"-","-","-","-","-"};
thread_local char burst_cs[48]="-";
VKAPI_ATTR VkResult VKAPI_CALL burst_allocate(VkDevice d,const VkMemoryAllocateInfo* info,const VkAllocationCallbacks* a,VkDeviceMemory* out) {
    if(!burst_mode.load())return burst_real_allocate(d,info,a,out);
    BurstScope scope("AllocateMemory");bool large=info->allocationSize>=(16ull<<20);
    if(large)log("RDVK_VK_ALLOC phase=begin id=%llu t_ns=%llu kb=%llu type=%u",(unsigned long long)scope.id,
        (unsigned long long)mono_ns(),(unsigned long long)(info->allocationSize>>10),info->memoryTypeIndex);
    VkResult r=burst_real_allocate(d,info,a,out);
    if(large)log("RDVK_VK_ALLOC phase=end id=%llu t_ns=%llu result=%d memory=%llx",(unsigned long long)scope.id,
        (unsigned long long)mono_ns(),int(r),(unsigned long long)(r==VK_SUCCESS?uint64_t(uintptr_t(*out)):0));
    return r;
}
VKAPI_ATTR VkResult VKAPI_CALL burst_image(VkDevice d,const VkImageCreateInfo* info,const VkAllocationCallbacks* a,VkImage* out) {
    if(!burst_mode.load())return burst_real_image(d,info,a,out);
    BurstScope scope("CreateImage");bool emit=burst_small_event()||std::max(info->extent.width,info->extent.height)>=512||info->extent.depth>1||info->arrayLayers>1||info->samples>VK_SAMPLE_COUNT_1_BIT;
    if(emit)log("RDVK_VK_IMAGE phase=begin id=%llu t_ns=%llu %ux%ux%u format=%d mips=%u layers=%u samples=%u usage=0x%x flags=0x%x",
        (unsigned long long)scope.id,(unsigned long long)mono_ns(),info->extent.width,info->extent.height,info->extent.depth,int(info->format),
        info->mipLevels,info->arrayLayers,unsigned(info->samples),info->usage,info->flags);
    VkResult r=burst_real_image(d,info,a,out);VkMemoryRequirements req{};if(r==VK_SUCCESS)vk.vkGetImageMemoryRequirements(d,*out,&req);
    if(emit||req.size>=(16ull<<20))log("RDVK_VK_IMAGE phase=end id=%llu t_ns=%llu result=%d image=%llx required_kb=%llu %ux%ux%u format=%d mips=%u layers=%u",
        (unsigned long long)scope.id,(unsigned long long)mono_ns(),int(r),(unsigned long long)(r==VK_SUCCESS?uint64_t(uintptr_t(*out)):0),(unsigned long long)(req.size>>10),
        info->extent.width,info->extent.height,info->extent.depth,int(info->format),info->mipLevels,info->arrayLayers);
    return r;
}
VKAPI_ATTR VkResult VKAPI_CALL burst_graphics(VkDevice d,VkPipelineCache cache,uint32_t count,const VkGraphicsPipelineCreateInfo* info,const VkAllocationCallbacks* a,VkPipeline* out) {
    if(!burst_mode.load())return burst_real_graphics(d,cache,count,info,a,out);
    BurstScope scope("CreateGraphicsPipelines");uint32_t stages=0;for(uint32_t i=0;i<count;++i)for(uint32_t j=0;j<info[i].stageCount;++j)stages|=info[i].pStages[j].stage;
    log("RDVK_BURST api=%s phase=begin id=%llu t_ns=%llu count=%u stages=0x%x",scope.api,(unsigned long long)scope.id,(unsigned long long)mono_ns(),count,stages);
    VkResult r=burst_real_graphics(d,cache,count,info,a,out);log("RDVK_BURST api=%s phase=end id=%llu t_ns=%llu result=%d",scope.api,(unsigned long long)scope.id,(unsigned long long)mono_ns(),int(r));return r;
}
VKAPI_ATTR VkResult VKAPI_CALL burst_compute(VkDevice d,VkPipelineCache cache,uint32_t count,const VkComputePipelineCreateInfo* info,const VkAllocationCallbacks* a,VkPipeline* out) {
    if(!burst_mode.load())return burst_real_compute(d,cache,count,info,a,out);
    BurstScope scope("CreateComputePipelines");log("RDVK_BURST api=%s phase=begin id=%llu t_ns=%llu count=%u",scope.api,(unsigned long long)scope.id,(unsigned long long)mono_ns(),count);
    VkResult r=burst_real_compute(d,cache,count,info,a,out);log("RDVK_BURST api=%s phase=end id=%llu t_ns=%llu result=%d",scope.api,(unsigned long long)scope.id,(unsigned long long)mono_ns(),int(r));return r;
}
VKAPI_ATTR VkResult VKAPI_CALL burst_end(VkCommandBuffer cmd) {
    if(!burst_mode.load())return burst_real_end(cmd);
    BurstScope scope("EndCommandBuffer");log("RDVK_BURST api=%s phase=begin id=%llu t_ns=%llu",scope.api,(unsigned long long)scope.id,(unsigned long long)mono_ns());
    VkResult r=burst_real_end(cmd);log("RDVK_BURST api=%s phase=end id=%llu t_ns=%llu result=%d",scope.api,(unsigned long long)scope.id,(unsigned long long)mono_ns(),int(r));return r;
}
VKAPI_ATTR VkResult VKAPI_CALL burst_submit(VkQueue q,uint32_t count,const VkSubmitInfo* info,VkFence fence) {
    if(!burst_mode.load())return burst_real_submit(q,count,info,fence);
    BurstScope scope("QueueSubmit");log("RDVK_BURST api=%s phase=begin id=%llu t_ns=%llu count=%u",scope.api,(unsigned long long)scope.id,(unsigned long long)mono_ns(),count);
    VkResult r=burst_real_submit(q,count,info,fence);log("RDVK_BURST api=%s phase=end id=%llu t_ns=%llu result=%d",scope.api,(unsigned long long)scope.id,(unsigned long long)mono_ns(),int(r));return r;
}
void burst_draw_begin(BurstScope& scope,uint32_t count,uint32_t instances) {
    log("RDVK_BURST_DRAW phase=begin id=%llu t_ns=%llu api=%s count=%u instances=%u vs=%s hs=%s ds=%s gs=%s ps=%s",
        (unsigned long long)scope.id,(unsigned long long)mono_ns(),scope.api,count,instances,burst_stages[0],burst_stages[1],burst_stages[2],burst_stages[3],burst_stages[4]);
}
VKAPI_ATTR void VKAPI_CALL burst_draw(VkCommandBuffer cmd,uint32_t count,uint32_t inst,uint32_t first,uint32_t baseinst) {
    if(!burst_mode.load()){burst_real_draw(cmd,count,inst,first,baseinst);return;}
    BurstScope scope("CmdDraw");bool emit=(burst_stages[1][0]!='-'||burst_stages[3][0]!='-')&&burst_small_event();if(emit)burst_draw_begin(scope,count,inst);
    burst_real_draw(cmd,count,inst,first,baseinst);if(emit)log("RDVK_BURST_DRAW phase=end id=%llu t_ns=%llu",(unsigned long long)scope.id,(unsigned long long)mono_ns());
}
VKAPI_ATTR void VKAPI_CALL burst_indexed(VkCommandBuffer cmd,uint32_t count,uint32_t inst,uint32_t first,int32_t base,uint32_t baseinst) {
    if(!burst_mode.load()){burst_real_indexed(cmd,count,inst,first,base,baseinst);return;}
    BurstScope scope("CmdDrawIndexed");bool emit=(burst_stages[1][0]!='-'||burst_stages[3][0]!='-')&&burst_small_event();if(emit)burst_draw_begin(scope,count,inst);
    burst_real_indexed(cmd,count,inst,first,base,baseinst);if(emit)log("RDVK_BURST_DRAW phase=end id=%llu t_ns=%llu",(unsigned long long)scope.id,(unsigned long long)mono_ns());
}
VKAPI_ATTR void VKAPI_CALL burst_dispatch(VkCommandBuffer cmd,uint32_t x,uint32_t y,uint32_t z) {
    if(!burst_mode.load()){burst_real_dispatch(cmd,x,y,z);return;}
    BurstScope scope("CmdDispatch");bool emit=burst_small_event();
    if(emit)log("RDVK_BURST_DISPATCH phase=begin id=%llu t_ns=%llu groups=%u/%u/%u cs=%s",(unsigned long long)scope.id,(unsigned long long)mono_ns(),x,y,z,burst_cs);
    burst_real_dispatch(cmd,x,y,z);if(emit)log("RDVK_BURST_DISPATCH phase=end id=%llu t_ns=%llu",(unsigned long long)scope.id,(unsigned long long)mono_ns());
}
VKAPI_ATTR VkResult VKAPI_CALL burst_bind_image(VkDevice d,VkImage image,VkDeviceMemory memory,VkDeviceSize offset) {
    if(!burst_mode.load())return burst_real_bind_image(d,image,memory,offset);
    BurstScope scope("BindImageMemory");return burst_real_bind_image(d,image,memory,offset);
}
VKAPI_ATTR VkResult VKAPI_CALL burst_sets(VkDevice d,const VkDescriptorSetAllocateInfo* info,VkDescriptorSet* out) {
    if(!burst_mode.load())return burst_real_sets(d,info,out);
    BurstScope scope("AllocateDescriptorSets");return burst_real_sets(d,info,out);
}
VKAPI_ATTR VkResult VKAPI_CALL burst_pool(VkDevice d,const VkDescriptorPoolCreateInfo* info,const VkAllocationCallbacks* a,VkDescriptorPool* out) {
    if(!burst_mode.load())return burst_real_pool(d,info,a,out);
    BurstScope scope("CreateDescriptorPool");return burst_real_pool(d,info,a,out);
}
VKAPI_ATTR void VKAPI_CALL burst_copy_image(VkCommandBuffer c,VkBuffer source,VkImage image,VkImageLayout layout,uint32_t count,const VkBufferImageCopy* regions) {
    if(!burst_mode.load()){burst_real_copy_image(c,source,image,layout,count,regions);return;}
    BurstScope scope("CopyBufferToImage");burst_real_copy_image(c,source,image,layout,count,regions);
}
VKAPI_ATTR void VKAPI_CALL burst_destroy_command(VkDevice d,VkCommandPool pool,const VkAllocationCallbacks* a) {
    if(!burst_mode.load()){burst_real_destroy_command(d,pool,a);return;}
    BurstScope scope("DestroyCommandPool");burst_real_destroy_command(d,pool,a);
}
VKAPI_ATTR VkResult VKAPI_CALL burst_reset_command(VkDevice d,VkCommandPool pool,VkCommandPoolResetFlags flags) {
    if(!burst_mode.load())return burst_real_reset_command(d,pool,flags);
    BurstScope scope("ResetCommandPool");return burst_real_reset_command(d,pool,flags);
}
void burst_install() {
    if(!burst_armed)return;
    burst_real_allocate=vk.vkAllocateMemory;vk.vkAllocateMemory=burst_allocate;
    burst_real_image=vk.vkCreateImage;vk.vkCreateImage=burst_image;
    burst_real_graphics=vk.vkCreateGraphicsPipelines;vk.vkCreateGraphicsPipelines=burst_graphics;
    burst_real_compute=vk.vkCreateComputePipelines;vk.vkCreateComputePipelines=burst_compute;
    burst_real_end=vk.vkEndCommandBuffer;vk.vkEndCommandBuffer=burst_end;
    burst_real_submit=vk.vkQueueSubmit;vk.vkQueueSubmit=burst_submit;
    burst_real_draw=vk.vkCmdDraw;vk.vkCmdDraw=burst_draw;
    burst_real_indexed=vk.vkCmdDrawIndexed;vk.vkCmdDrawIndexed=burst_indexed;
    burst_real_dispatch=vk.vkCmdDispatch;vk.vkCmdDispatch=burst_dispatch;
    burst_real_bind_image=vk.vkBindImageMemory;vk.vkBindImageMemory=burst_bind_image;
    burst_real_sets=vk.vkAllocateDescriptorSets;vk.vkAllocateDescriptorSets=burst_sets;
    burst_real_pool=vk.vkCreateDescriptorPool;vk.vkCreateDescriptorPool=burst_pool;
    burst_real_copy_image=vk.vkCmdCopyBufferToImage;vk.vkCmdCopyBufferToImage=burst_copy_image;
    burst_real_destroy_command=vk.vkDestroyCommandPool;vk.vkDestroyCommandPool=burst_destroy_command;
    burst_real_reset_command=vk.vkResetCommandPool;vk.vkResetCommandPool=burst_reset_command;
}
} // namespace
void burst_trace_poll() {
    if(!burst_armed)return;
    std::string value=property("debug.fp.rdvk_burst_trace");unsigned mode=value=="2"?2:value=="1"?1:0;
    unsigned old=burst_mode.exchange(mode);if(old!=mode)log("RDVK_BURST_MODE t_ns=%llu mode=%u private_binds_kb=%llu",(unsigned long long)mono_ns(),mode,(unsigned long long)(burst_private_bytes.load()>>10));
}
void burst_trace_stages(const char* vs,const char* hs,const char* ds,const char* gs,const char* ps) {
    if(!burst_mode.load(std::memory_order_relaxed))return;
    const char* values[]={vs,hs,ds,gs,ps};for(unsigned i=0;i<5;++i)snprintf(burst_stages[i],sizeof(burst_stages[i]),"%s",values[i]?values[i]:"-");
}
void burst_trace_compute(const char* cs) {if(burst_mode.load(std::memory_order_relaxed))snprintf(burst_cs,sizeof(burst_cs),"%s",cs?cs:"-");}
