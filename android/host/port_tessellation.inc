/* Same active-localization lookup and Android dialog path as port_help.inc. */
extern int frostpunk_android_tessellation_warning(const uint16_t *const*,const uint32_t*) __attribute__((weak));
static void fp_port_tessellation_warning(CPU *cpu) {
    if(!fp_port_tessellation_pending())return;
    if(!frostpunk_android_tessellation_warning){frostpunk_tessellation_answer(0);return;}
    const char *keys[]={"UI/Android/Tessellation","UI/Android/TessellationWarning",
                        "UI/Android/TessellationConfirm","UI/Android/TessellationCancel"};
    const uint16_t *texts[4];uint32_t lengths[4];
    CPU call=*cpu;uint64_t stack=(cpu->rsp-512)&~UINT64_C(15);
    uint64_t localization=rd64(UINT64_C(0x142983988)+(uint64_t)g_image_delta);
    if(!localization)goto cancel;
    for(unsigned i=0;i<4;++i){
        call.rsp=stack;call.rcx=localization;call.rdx=(uintptr_t)keys[i];
        call.r8=UINT64_C(0x142980530)+(uint64_t)g_image_delta;call.r9=0;
        wr64(stack+0x20,1);wr64(stack+0x28,1);
        push64(&call,UINT64_C(0xe5ee0010));dispatch(&call,UINT64_C(0x140E84CD0));
        if(call.rsp!=stack||!call.rax)goto cancel;
        uint64_t text=rd64(call.rax);lengths[i]=0;if(!text)goto cancel;
        while(lengths[i]<8192&&rd16(text+2*lengths[i]))++lengths[i];
        if(!lengths[i]||lengths[i]==8192)goto cancel;
        texts[i]=(const uint16_t*)(uintptr_t)text;
    }
    if(frostpunk_android_tessellation_warning(texts,lengths))return;
cancel:
    frostpunk_tessellation_answer(0);
}
