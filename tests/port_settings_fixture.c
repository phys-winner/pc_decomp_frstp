#define _GNU_SOURCE
#include "port_settings.h"
#include "cpu64.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
static unsigned debug_calls;
static int geometry_level;
void frostpunk_geometry_detail(int level){geometry_level=level;}
int64_t g_image_delta;
static void L_000140E1DC20(CPU *c){c->rsp+=8;}
void fp_dispatch_main(CPU *c,uint64_t target,void (*linked)(CPU*)){
 assert(target==UINT64_C(0x140e1dc20)&&linked==L_000140E1DC20);linked(c);
}
#include "render_defaults_production.inc"
static unsigned option_creates,option_destroys;
static unsigned warning_shown,warning_missing,warning_calls;
static uint64_t warning_slot;
static const uint16_t warning_text[]={0x0422,0xd83d,0xde00,0};
#include "port_tessellation.inc"
int frostpunk_android_tessellation_warning(const uint16_t *const *texts,const uint32_t *lengths){
 for(unsigned i=0;i<4;++i)assert(texts[i]==warning_text&&lengths[i]==3);
 ++warning_shown;return 1;
}
void dispatch(CPU *c,uint64_t target){
 if(target==UINT64_C(0x140E84CD0)){
  const char *keys[]={"UI/Android/Tessellation","UI/Android/TessellationWarning","UI/Android/TessellationConfirm","UI/Android/TessellationCancel"};
  assert(c->rcx==1234&&c->r8==GVA(0x142980530)&&!c->r9&&warning_calls<4);
  assert(rd64(c->rsp+0x28)==1&&rd64(c->rsp+0x30)==1);
  assert(!strcmp((const char*)(uintptr_t)c->rdx,keys[warning_calls++]));
  warning_slot=warning_missing?0:(uintptr_t)warning_text;c->rax=(uintptr_t)&warning_slot;
 }
 else if(target==UINT64_C(0x140E538C0)){wr64(c->rcx,(uintptr_t)strdup((const char*)(uintptr_t)c->rdx));++option_creates;}
 else if(target==UINT64_C(0x140E52950)){free((void*)(uintptr_t)rd64(c->rcx));wr64(c->rcx,0);++option_destroys;}
 else if(target==UINT64_C(0x141A14E20)){
  uint32_t count=rd32(c->rcx+0x30);assert(count<rd32(c->rcx+0x34));uint64_t at=rd64(c->rcx+0x28)+(uint64_t)count*16;
  wr32(at,(uint32_t)c->rdx);wr64(at+8,rd64(c->r8));wr64(c->r8,0);wr32(c->rcx+0x30,count+1);
 }else assert(!"unknown frame options dispatch");
 c->rsp+=8;
}
#include "frame_options_production.inc"
static void check_frame_options(CPU *cpu){
 unsigned char row[0x80]={0},options[(FP_MAX_FRAME_LIMITS+1)*16]={0};wr32((uintptr_t)row+0x20,28);wr64((uintptr_t)row+0x28,(uintptr_t)options);
 wr32((uintptr_t)row+0x30,1);wr32((uintptr_t)row+0x34,FP_MAX_FRAME_LIMITS+1);wr64((uintptr_t)options+8,(uintptr_t)"Auto");
 uint32_t rates[]={60,90,120};fp_port_frame_rates_configure(rates,3);fp_port_setting_set(FP_SETTING_FRAME_LIMIT,120);
 const uint32_t expected[]={30,45,60,90,120};
 CPU saved=*cpu;fp_frame_options(cpu,(uintptr_t)row);assert(!memcmp(cpu,&saved,sizeof(saved)));
 assert(rd32((uintptr_t)row+0x30)==6&&option_creates==5&&!option_destroys);
 for(unsigned i=0;i<5;++i)assert(rd32((uintptr_t)options+(i+1)*16)==expected[i]);
 assert(!strcmp((const char*)(uintptr_t)rd64((uintptr_t)options+24),"30 FPS"));
 fp_frame_options(cpu,(uintptr_t)row);assert(option_creates==5&&!option_destroys&&rd32((uintptr_t)row+0x30)==6);
 uint32_t many[FP_MAX_FRAME_LIMITS/2];
 for(unsigned i=0;i<FP_MAX_FRAME_LIMITS/2;++i)many[i]=128+2*i;
 fp_port_frame_rates_configure(many,FP_MAX_FRAME_LIMITS/2);fp_frame_options(cpu,(uintptr_t)row);
 assert(rd32((uintptr_t)row+0x30)==FP_MAX_FRAME_LIMITS+1);
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,128);
 uint32_t changed[]={60,120};fp_port_frame_rates_configure(changed,2);fp_frame_options(cpu,(uintptr_t)row);
 assert(rd32((uintptr_t)row+0x30)==4&&option_creates==5+FP_MAX_FRAME_LIMITS+3&&option_destroys==5+FP_MAX_FRAME_LIMITS);
 assert(rd32((uintptr_t)options+16)==30&&rd32((uintptr_t)options+32)==60&&rd32((uintptr_t)options+48)==120);
 assert(!fp_port_setting_get(FP_SETTING_FRAME_LIMIT)&&frostpunk_android_frame_limit()==120);
 assert(!strcmp((const char*)(uintptr_t)rd64((uintptr_t)options+8),"Auto"));
 for(unsigned n=0;n<100;++n)fp_frame_options(cpu,(uintptr_t)row);
 assert(option_creates==5+FP_MAX_FRAME_LIMITS+3&&option_destroys==5+FP_MAX_FRAME_LIMITS&&!memcmp(cpu,&saved,sizeof(saved)));
 for(unsigned i=1;i<4;++i)free((void*)(uintptr_t)rd64((uintptr_t)options+i*16+8));
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,0);
}
static void check_output_labels(CPU *cpu) {
 unsigned char row[0x80]={0},slots[10*16]={0};
 static const uint32_t scales[]={20,30,40,50,60,67,75,80,90,100};
 char literal[10][8];
 wr32((uintptr_t)row+0x20,21);wr64((uintptr_t)row+0x28,(uintptr_t)slots);wr32((uintptr_t)row+0x30,10);wr32((uintptr_t)row+0x34,10);
 for(unsigned i=0;i<10;++i){snprintf(literal[i],sizeof literal[i],"%u%%",scales[i]);wr32((uintptr_t)slots+i*16,scales[i]);wr64((uintptr_t)slots+i*16+8,(uintptr_t)literal[i]);}
 unsigned created=option_creates,destroyed=option_destroys;
 fp_output_labels(cpu,(uintptr_t)row);assert(option_creates==created&&option_destroys==destroyed);
 fp_output_display_size(2780,1264);
 char label[48];assert(fp_output_resolution_label(50,label,sizeof label)&&!strcmp(label,"1390x632 (50%)"));
 assert(fp_output_resolution_label(20,label,sizeof label)&&!strcmp(label,"556x252 (20%)"));
 assert(fp_output_resolution_label(67,label,sizeof label)&&!strcmp(label,"1862x846 (67%)"));
 assert(fp_output_resolution_label(100,label,sizeof label)&&!strcmp(label,"2780x1264 (100%)"));
 assert(!fp_output_resolution_label(19,label,sizeof label));
 fp_output_labels(cpu,(uintptr_t)row);assert(option_creates==created+10&&option_destroys==destroyed);
 assert(!strcmp((const char*)(uintptr_t)rd64((uintptr_t)slots+3*16+8),"1390x632 (50%)"));
 assert(!strcmp((const char*)(uintptr_t)rd64((uintptr_t)slots+8),"556x252 (20%)"));
 fp_output_labels(cpu,(uintptr_t)row);assert(option_creates==created+10&&option_destroys==destroyed);
 for(unsigned i=0;i<10;++i)free((void*)(uintptr_t)rd64((uintptr_t)slots+i*16+8));
}
void fp_mobile_debug_menu_request(void){++debug_calls;}
int main(void){
 _Alignas(16) unsigned char renderer[0x200]={0},stack[1024];
 CPU cpu={.rcx=(uintptr_t)renderer,.rsp=(uintptr_t)stack+sizeof(stack)-32};
 push64(&cpu,0);L_000140E5C1A0(&cpu);
 assert(rdss((uintptr_t)renderer+0xf4)==1.0f&&rdss((uintptr_t)renderer+0xf8)==.25f);
 check_frame_options(&cpu);
 check_output_labels(&cpu);
#ifdef __ANDROID__
 char folder[]="/data/local/tmp/fp-settings-XXXXXX";
#else
 char folder[]="/tmp/fp-settings-XXXXXX";
#endif
 assert(mkdtemp(folder));
 fp_port_settings_load(folder);
 assert(fp_port_setting_get(FP_SETTING_BUILDING_MODELS)==0&&geometry_level==5);
 assert(fp_port_setting_get(FP_SETTING_MODEL_DETAIL)==5);
 assert(fp_port_setting_get(FP_SETTING_UI_SCALE)==200&&frostpunk_dxvk_object_highlight()==1);
 fp_port_setting_set(FP_SETTING_UI_SCALE,150);fp_port_settings_load(folder);
 assert(fp_port_setting_get(FP_SETTING_UI_SCALE)==150&&fp_port_setting_get(FP_SETTING_OUTPUT_SCALE)==50);
 /* Switch interface: off by default; the pre-2026-11-14 key switch_ui= is ignored. */
 assert(fp_port_setting_get(FP_SETTING_SWITCH_UI)==0&&frostpunk_switch_ui()==0);
 {char legacy[256];snprintf(legacy,sizeof(legacy),"%s/port-settings.txt",folder);FILE*l=fopen(legacy,"w");assert(l);
  fputs("switch_ui=1\n",l);assert(!fclose(l));fp_port_settings_load(folder);assert(!fp_port_setting_get(FP_SETTING_SWITCH_UI)&&!frostpunk_switch_ui());
  assert(!unlink(legacy));}
 fp_port_setting_set(FP_SETTING_SWITCH_UI,1);assert(fp_port_setting_get(FP_SETTING_SWITCH_UI)==1&&frostpunk_switch_ui()==0);
 fp_port_setting_set(FP_SETTING_SWITCH_UI,2);assert(fp_port_setting_get(FP_SETTING_SWITCH_UI)==1);
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_SWITCH_UI)==1&&frostpunk_switch_ui()==1);
 fp_port_setting_set(FP_SETTING_SWITCH_UI,0);assert(frostpunk_switch_ui()==1);
 fp_port_settings_load(folder);assert(!fp_port_setting_get(FP_SETTING_SWITCH_UI)&&!frostpunk_switch_ui());
 assert(fp_port_setting_get(FP_SETTING_OUTPUT_SCALE)==50&&frostpunk_dxvk_mobile_effects()==1);
 assert(frostpunk_dxvk_upscaler()==0);
 uint32_t rates[]={60,90,120};fp_port_frame_rates_configure(rates,3);
 assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==0&&frostpunk_android_frame_limit()==120);
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,45);fp_port_setting_set(FP_SETTING_FRAME_LIMIT,75);
 assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==45&&frostpunk_android_frame_limit()==45);
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==45);
 uint32_t slower[]={60};fp_port_frame_rates_configure(slower,1);
 assert(!fp_port_setting_get(FP_SETTING_FRAME_LIMIT)&&frostpunk_android_frame_limit()==60);
 uint32_t invalid[]={60,60};fp_port_frame_rates_configure(invalid,2);
 uint32_t actual[FP_MAX_FRAME_LIMITS];assert(fp_port_frame_rates(actual)==2&&actual[0]==30&&actual[1]==60);
 fp_port_frame_rates_configure(rates,3);fp_port_setting_set(FP_SETTING_FRAME_LIMIT,30);
 struct timespec begin,end;assert(!clock_gettime(CLOCK_MONOTONIC,&begin));
 for(unsigned i=0;i<6;++i)frostpunk_android_frame_pace();
 assert(!clock_gettime(CLOCK_MONOTONIC,&end));
 int64_t elapsed=(int64_t)(end.tv_sec-begin.tv_sec)*INT64_C(1000000000)+end.tv_nsec-begin.tv_nsec;
 assert(elapsed>=INT64_C(1000000000)*5/30);
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,0);assert(frostpunk_android_frame_limit()==120);
 fp_port_setting_set(FP_SETTING_OUTPUT_SCALE,20);fp_port_setting_set(FP_SETTING_OUTPUT_SCALE,19);
 assert(fp_port_setting_get(FP_SETTING_OUTPUT_SCALE)==20);
 fp_port_setting_set(FP_SETTING_UPSCALER,2);fp_port_setting_set(FP_SETTING_UPSCALER,3);assert(frostpunk_dxvk_upscaler()==2);
 fp_port_settings_load(folder);assert(frostpunk_dxvk_upscaler()==2);
 frostpunk_dxvk_upscaler_failed(7);assert(frostpunk_dxvk_upscaler()==1);
 fp_port_settings_load(folder);assert(frostpunk_dxvk_upscaler()==1);
 fp_port_setting_set(FP_SETTING_UPSCALER,0);frostpunk_dxvk_upscaler_failed(7);assert(!frostpunk_dxvk_upscaler());
 for(unsigned scale=100;scale<=200;scale+=10){fp_port_setting_set(FP_SETTING_UI_SCALE,scale);assert(fp_port_setting_get(FP_SETTING_UI_SCALE)==scale);}
 fp_port_setting_set(FP_SETTING_UI_SCALE,201);fp_port_setting_set(FP_SETTING_UI_SCALE,101);assert(fp_port_setting_get(FP_SETTING_UI_SCALE)==200);
 fp_port_setting_set(FP_SETTING_MOBILE_EFFECTS,1);fp_port_setting_set(FP_SETTING_OBJECT_HIGHLIGHT,0);
 assert(frostpunk_dxvk_mobile_effects()==1&&!frostpunk_dxvk_object_highlight());
 fp_port_setting_set(FP_SETTING_OBJECT_HIGHLIGHT,1);fp_port_setting_set(FP_SETTING_MOBILE_EFFECTS,0);
 assert(!frostpunk_dxvk_mobile_effects()&&frostpunk_dxvk_object_highlight()==1&&geometry_level==5);
 fp_port_setting_set(FP_SETTING_DEBUG_MENU,1);assert(!debug_calls&&fp_port_setting_get(FP_SETTING_DEBUG_MENU)==1);
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_DEBUG_MENU)==1);
 fp_port_setting_set(FP_SETTING_DEBUG_MENU,0);assert(!debug_calls&&!fp_port_setting_get(FP_SETTING_DEBUG_MENU));
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_UI_SCALE)==200);
 char path[256];snprintf(path,sizeof(path),"%s/port-settings.txt",folder);FILE*f=fopen(path,"w");assert(f);fputs("touch_offset=128\nui_scale=101\nobject_highlight=9\ndebug_menu=1\n",f);assert(!fclose(f));
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_UI_SCALE)==200&&frostpunk_dxvk_object_highlight()==1);
 assert(fp_port_setting_get(FP_SETTING_DEBUG_MENU)==1&&!debug_calls);
 fp_port_setting_set(FP_SETTING_UI_SCALE,200);fp_port_setting_set(FP_SETTING_SWITCH_UI,1);
 f=fopen(path,"r");assert(f);char persisted[1024]={0};assert(fread(persisted,1,sizeof(persisted)-1,f)>0);assert(!fclose(f));
 assert(!strstr(persisted,"touch_offset")&&strstr(persisted,"ui_scale=200"));
 setenv("FROSTPUNK_PORT_DATA","0",1);setenv("FROSTPUNK_SWITCH_DATA","0",1);
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_UI_SCALE)==100&&!fp_port_setting_get(FP_SETTING_SWITCH_UI)&&!frostpunk_switch_ui());
 fp_port_setting_set(FP_SETTING_UI_SCALE,200);fp_port_setting_set(FP_SETTING_SWITCH_UI,1);
 assert(fp_port_setting_get(FP_SETTING_UI_SCALE)==100&&!fp_port_setting_get(FP_SETTING_SWITCH_UI));
 setenv("FROSTPUNK_PORT_DATA","1",1);setenv("FROSTPUNK_SWITCH_DATA","1",1);
 fp_port_setting_set(FP_SETTING_UI_SCALE,200);fp_port_setting_set(FP_SETTING_SWITCH_UI,1);fp_port_settings_load(folder);
 assert(fp_port_setting_get(FP_SETTING_UI_SCALE)==200&&frostpunk_switch_ui());
 fp_port_setting_set(FP_SETTING_MOBILE_EFFECTS,1);
 setenv("PORT_OPTION_SWITCH_GRAPHICS","0",1);fp_port_settings_load(folder);
 assert(!frostpunk_dxvk_mobile_effects());for(unsigned group=0;group<FP_GFX_COUNT;++group)assert(frostpunk_mobile_graphics_pc(group)&&!frostpunk_mobile_graphics_reduced(group));
 setenv("PORT_OPTION_SWITCH_GRAPHICS","1",1);fp_port_settings_load(folder);
 assert(frostpunk_dxvk_mobile_effects());for(unsigned group=0;group<FP_GFX_COUNT;++group)assert(frostpunk_mobile_graphics_pc(group)==(group==FP_GFX_SNOW)&&frostpunk_mobile_graphics_reduced(group)==(group!=FP_GFX_SNOW));
 fp_port_setting_set(FP_SETTING_MODEL_DETAIL,3);assert(fp_port_setting_get(FP_SETTING_MODEL_DETAIL)==3);
 fp_port_setting_set(FP_SETTING_MODEL_DETAIL,6);assert(fp_port_setting_get(FP_SETTING_MODEL_DETAIL)==3);
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_MODEL_DETAIL)==3);
 fp_port_setting_set(FP_SETTING_MODEL_DETAIL,0);assert(!fp_port_setting_get(FP_SETTING_MODEL_DETAIL));
 assert(fp_port_setting_get(FP_SETTING_BUILDING_MODELS)==0&&geometry_level==5);
 fp_port_setting_set(FP_SETTING_BUILDING_MODELS,0);assert(!fp_port_setting_get(FP_SETTING_BUILDING_MODELS));
 fp_port_setting_set(FP_SETTING_BUILDING_MODELS,5);assert(!fp_port_setting_get(FP_SETTING_BUILDING_MODELS));
 fp_port_settings_load(folder);assert(!fp_port_setting_get(FP_SETTING_BUILDING_MODELS));
 fp_port_setting_set(FP_SETTING_MODEL_DETAIL,1);assert(fp_port_setting_get(FP_SETTING_MODEL_DETAIL)==1);
 assert(fp_port_setting_get(FP_SETTING_BUILDING_MODELS)==4);
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_MODEL_DETAIL)==1);
 assert(fp_port_setting_get(FP_SETTING_BUILDING_MODELS)==4);
 fp_port_setting_set(FP_SETTING_BUILDING_MODELS,3);
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_BUILDING_MODELS)==3&&geometry_level==2);
 /* Driver defaults, validation, confirmation/cancellation, and persistence. */
 assert(!unlink(path));
 setenv("FROSTPUNK_VULKAN_DRIVER","panvk",1);fp_port_settings_load(folder);
 assert(!fp_port_setting_get(FP_SETTING_TESSELLATION));
 fp_port_setting_set(FP_SETTING_TESSELLATION,1);
 assert(fp_port_tessellation_pending()&&!fp_port_setting_get(FP_SETTING_TESSELLATION)&&access(path,F_OK));
 _Alignas(16) unsigned char image[0x4000]={0};
 g_image_delta=(int64_t)(uintptr_t)image-INT64_C(0x142980000);
 wr64(GVA(0x142983988),1234);CPU before=cpu;
 fp_port_tessellation_warning(&cpu);assert(warning_shown==1&&warning_calls==4&&!memcmp(&cpu,&before,sizeof(cpu)));
 frostpunk_tessellation_answer(0);assert(!fp_port_tessellation_pending()&&!fp_port_setting_get(FP_SETTING_TESSELLATION));
 fp_port_setting_set(FP_SETTING_TESSELLATION,1);warning_missing=1;warning_calls=0;
 fp_port_tessellation_warning(&cpu);assert(!fp_port_tessellation_pending()&&!fp_port_setting_get(FP_SETTING_TESSELLATION)&&warning_shown==1);
 warning_missing=0;warning_calls=0;
 fp_port_setting_set(FP_SETTING_TESSELLATION,1);fp_port_tessellation_warning(&cpu);frostpunk_tessellation_answer(1);
 assert(fp_port_setting_get(FP_SETTING_TESSELLATION)&&!fp_port_tessellation_pending());
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_TESSELLATION));
 fp_port_setting_set(FP_SETTING_TESSELLATION,2);assert(fp_port_setting_get(FP_SETTING_TESSELLATION));
 fp_port_setting_set(FP_SETTING_TESSELLATION,0);fp_port_settings_load(folder);assert(!fp_port_setting_get(FP_SETTING_TESSELLATION));
 frostpunk_tessellation_answer(1);assert(!fp_port_setting_get(FP_SETTING_TESSELLATION));
 fp_port_setting_set(FP_SETTING_TESSELLATION,1);fp_port_setting_set(FP_SETTING_TESSELLATION,0);
 frostpunk_tessellation_answer(1);assert(!fp_port_setting_get(FP_SETTING_TESSELLATION));
 assert(!unlink(path));setenv("FROSTPUNK_VULKAN_DRIVER","turnip",1);fp_port_settings_load(folder);
 assert(!fp_port_setting_get(FP_SETTING_TESSELLATION));
 setenv("FROSTPUNK_VULKAN_DRIVER","system",1);fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_TESSELLATION));
 unsetenv("FROSTPUNK_VULKAN_DRIVER");fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_TESSELLATION));
 fp_port_setting_set(FP_SETTING_TESSELLATION,0);
 assert(!unlink(path)&&!rmdir(folder));
 puts("{\"success\":true,\"model_and_building_defaults_lowest\":true,\"render_default_100\":true,\"output_default_50\":true,\"phone_and_tablet_default_200\":true,\"saved_ui_150_preserved_at_output_50\":true,\"ui_scale_range_step_10\":true,\"highlight_independent\":true,\"debug_action\":true,\"persistence\":true,\"invalid_settings\":true,\"tessellation_defaults_confirmation_cancel_persistence\":true,\"localized_warning_abi_cpu_preserved\":true}");
}
