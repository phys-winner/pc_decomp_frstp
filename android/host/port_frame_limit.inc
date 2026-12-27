/* Row 28 "Frame limit" (unit 0959): the live option list, and "Custom..." with its Android dialog.
 *
 * Settings rows keep their options at +0x28 (16 bytes each: value, text), their number at +0x30, the
 * shown option at +0x40 and the applied one at +0x44.  The arrow handlers of the settings panel
 * (1419D0B90 left, 1419D0BD0 right) step the row and tail-call 1419D0A00, which redraws the panel.
 * Landing on "Custom..." opens the dialog; its answer comes back from the Android UI thread, the limit
 * itself is applied there, and fp_port_frame_limit_update redraws the row on the game thread. */
extern int frostpunk_android_frame_limit_dialog(const uint16_t *const*,const uint32_t*,uint32_t,uint32_t,uint32_t) __attribute__((weak));
static struct {uint64_t panel,widget,row;uint32_t id,before;} fp_frame_limit_ask;

static uint64_t fp_frame_limit_call(const CPU *cpu,uint64_t function,uint64_t a,uint64_t b) {
    CPU c=*cpu;c.rsp=(c.rsp-512)&~UINT64_C(15);c.rcx=a;c.rdx=b;
    push64(&c,UINT64_C(0xe5ee0010));dispatch(&c,function);return c.rax;
}
static uint32_t fp_frame_limit_option(uint64_t row,uint32_t index) {
    return index<rd32(row+0x30)?rd32(rd64(row+0x28)+(uint64_t)index*16):0;
}
/* Rates of the display, then an exact limit that is not one of them, then "Custom...": the exact value
 * stands next to the option that changes it. */
static uint32_t fp_frame_limit_values(uint32_t values[FP_MAX_FRAME_LIMITS+2]) {
    uint32_t count=fp_port_frame_rates(values),limit=fp_port_setting_get(FP_SETTING_FRAME_LIMIT);
    unsigned listed=!limit;
    for(uint32_t i=0;i<count;++i)if(values[i]==limit)listed=1;
    if(!listed)values[count++]=limit;
    values[count++]=FP_FRAME_LIMIT_CUSTOM;
    return count;
}
static void fp_frame_options(CPU *cpu,uint64_t row) {
    if(!row||rd32(row+0x20)!=FP_SETTING_FRAME_LIMIT)return;
    uint32_t values[FP_MAX_FRAME_LIMITS+2],count=fp_frame_limit_values(values);
    uint64_t options=rd64(row+0x28);uint32_t previous=rd32(row+0x30);
    if(!options||!previous||previous>FP_MAX_FRAME_LIMITS+3)return;
    unsigned same=previous==count+1;
    for(uint32_t i=0;same&&i<count;++i)if(rd32(options+(uint64_t)(i+1)*16)!=values[i])same=0;
    if(same)return;
    CPU c=*cpu;c.rsp=(c.rsp-512)&~UINT64_C(15);
    for(uint32_t i=1;i<previous;++i){
        c.rcx=options+(uint64_t)i*16+8;push64(&c,UINT64_C(0xe5ee0010));dispatch(&c,UINT64_C(0x140E52950));
    }
    wr32(row+0x30,1);
    for(uint32_t i=0;i<count;++i){
        uint64_t string=c.rsp+0x60,text=c.rsp+0x80;
        wr64(string,0);
        if(values[i]==FP_FRAME_LIMIT_CUSTOM)snprintf((char*)(uintptr_t)text,32,"@UI/Android/FrameLimitCustom");
        else snprintf((char*)(uintptr_t)text,32,"%u FPS",values[i]);
        c.rcx=string;c.rdx=text;push64(&c,UINT64_C(0xe5ee0010));dispatch(&c,UINT64_C(0x140E538C0));
        c.rcx=row;c.rdx=values[i];c.r8=string;push64(&c,UINT64_C(0xe5ee0010));dispatch(&c,UINT64_C(0x141A14E20));
    }
}
/* Title and buttons in the game's language; the same lookup as port_tessellation.inc. */
static int fp_frame_limit_open(const CPU *cpu) {
    static const char *const keys[]={"UI/Android/FrameLimit","UI/Android/TextInputOK","UI/Android/TextInputCancel"};
    const uint16_t *texts[3];uint32_t lengths[3],minimum,maximum;
    uint64_t localization=rd64(UINT64_C(0x142983988)+(uint64_t)g_image_delta);
    if(!frostpunk_android_frame_limit_dialog||!localization)return 0;
    CPU call=*cpu;uint64_t stack=(cpu->rsp-512)&~UINT64_C(15);
    for(unsigned i=0;i<3;++i){
        call.rsp=stack;call.rcx=localization;call.rdx=(uintptr_t)keys[i];
        call.r8=UINT64_C(0x142980530)+(uint64_t)g_image_delta;call.r9=0;
        wr64(stack+0x20,1);wr64(stack+0x28,1);
        push64(&call,UINT64_C(0xe5ee0010));dispatch(&call,UINT64_C(0x140E84CD0));
        if(call.rsp!=stack||!call.rax)return 0;
        uint64_t text=rd64(call.rax);lengths[i]=0;if(!text)return 0;
        while(lengths[i]<256&&rd16(text+2*lengths[i]))++lengths[i];
        if(!lengths[i]||lengths[i]==256)return 0;
        texts[i]=(const uint16_t*)(uintptr_t)text;
    }
    fp_port_frame_limit_range(&minimum,&maximum);
    fp_port_frame_limit_opened();
    if(frostpunk_android_frame_limit_dialog(texts,lengths,minimum,maximum,frostpunk_android_frame_limit()))return 1;
    frostpunk_frame_limit_answer(0);
    return 0;
}
/* 141A17950 (previous option) and 141A17AE0 (next option) with the original bodies in `step`.  The arrow
 * handlers hold the panel in rdi and the row's widget in rbx across the call. */
static void fp_frame_limit_step(CPU *c,void (*step)(CPU *)) {
    uint64_t row=c->rcx,panel=c->rdi,widget=c->rbx,caller=rd64(c->rsp);
    uint32_t before=rd32(row+0x40);
    step(c);
    if(rd32(row+0x20)!=FP_SETTING_FRAME_LIMIT||fp_frame_limit_option(row,rd32(row+0x40))!=FP_FRAME_LIMIT_CUSTOM)return;
    if(fp_frame_limit_option(row,before)==FP_FRAME_LIMIT_CUSTOM)before=rd32(row+0x44); /* a second tap before the dialog appeared */
    if((caller!=UINT64_C(0x1419D0BAD)&&caller!=UINT64_C(0x1419D0BED))||rd64(widget+0x200)!=row||!fp_frame_limit_open(c)){
        wr32(row+0x40,before);return;
    }
    fp_frame_limit_ask.panel=panel;fp_frame_limit_ask.widget=widget;fp_frame_limit_ask.row=row;
    fp_frame_limit_ask.id=rd32(widget+0x1e4);fp_frame_limit_ask.before=before;
}
/* Every interface pass.  The panel and the row belong to the widget: once it has left the control list
 * they are gone too, and the next opening of the menu reads the stored limit anyway. */
void fp_port_frame_limit_update(CPU *cpu) {
    uint64_t row=fp_frame_limit_ask.row,widget=fp_frame_limit_ask.widget;
    if(!row)return;
    uint64_t list=rd64(GVA(0x142A89088));uint32_t count=rd32(GVA(0x142A89090)),i=0;
    if(!list||count>20000)count=0;
    while(i<count&&rd64(list+(uint64_t)i*16)!=widget)++i;
    if(i==count||rd32(widget+0x1e4)!=fp_frame_limit_ask.id||rd64(widget+0x200)!=row){fp_frame_limit_ask.row=0;return;}
    int confirmed;
    if(!fp_port_frame_limit_answered(&confirmed))return;
    fp_frame_limit_ask.row=0;
    uint32_t before=fp_frame_limit_ask.before,applied=fp_frame_limit_option(row,rd32(row+0x44));
    if(!confirmed&&before<rd32(row+0x30)&&applied!=FP_FRAME_LIMIT_CUSTOM)wr32(row+0x40,before);
    else {
        fp_frame_options(cpu,row);
        fp_frame_limit_call(cpu,UINT64_C(0x141A17F50),row,fp_port_setting_get(FP_SETTING_FRAME_LIMIT));
    }
    fp_frame_limit_call(cpu,UINT64_C(0x1419D0A00),fp_frame_limit_ask.panel,widget);
}
