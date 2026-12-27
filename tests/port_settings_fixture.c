#define _GNU_SOURCE
#include "port_settings.h"
#include "cpu64.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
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
static unsigned dialog_lookups,dialog_shown,dialog_available=1,selects,redraws;
static uint32_t dialog_minimum,dialog_maximum,dialog_value;
static uint64_t arrow_panel;
static const uint16_t warning_text[]={0x0422,0xd83d,0xde00,0};
#include "port_tessellation.inc"
#include "port_frame_limit.inc"
int frostpunk_android_tessellation_warning(const uint16_t *const *texts,const uint32_t *lengths){
 for(unsigned i=0;i<4;++i)assert(texts[i]==warning_text&&lengths[i]==3);
 ++warning_shown;return 1;
}
int frostpunk_android_frame_limit_dialog(const uint16_t *const *texts,const uint32_t *lengths,uint32_t minimum,uint32_t maximum,uint32_t value){
 for(unsigned i=0;i<3;++i)assert(texts[i]==warning_text&&lengths[i]==3);
 ++dialog_shown;dialog_minimum=minimum;dialog_maximum=maximum;dialog_value=value;return dialog_available;
}
void dispatch(CPU *c,uint64_t target){
 if(target==UINT64_C(0x140E84CD0)&&strcmp((const char*)(uintptr_t)c->rdx,"UI/Android/Tessellation")&&!strstr((const char*)(uintptr_t)c->rdx,"/Tessellation")){
  static const char *const keys[]={"UI/Android/FrameLimit","UI/Android/TextInputOK","UI/Android/TextInputCancel"};
  assert(c->rcx==1234&&rd64(c->rsp+0x28)==1&&rd64(c->rsp+0x30)==1);
  assert(!strcmp((const char*)(uintptr_t)c->rdx,keys[dialog_lookups++%3]));
  warning_slot=(uintptr_t)warning_text;c->rax=(uintptr_t)&warning_slot;
 }
 else if(target==UINT64_C(0x141A17F50)){ /* select by value: shown and applied option */
  uint32_t i=0;while(i<rd32(c->rcx+0x30)&&rd32(rd64(c->rcx+0x28)+(uint64_t)i*16)!=(uint32_t)c->rdx)++i;
  assert(i<rd32(c->rcx+0x30));wr32(c->rcx+0x40,i);wr32(c->rcx+0x44,i);++selects;
 }
 else if(target==UINT64_C(0x1419D0A00)){assert(c->rcx==arrow_panel);++redraws;}
 else if(target==UINT64_C(0x140E84CD0)){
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
 unsigned char row[0x80]={0},options[(FP_MAX_FRAME_LIMITS+3)*16]={0};wr32((uintptr_t)row+0x20,28);wr64((uintptr_t)row+0x28,(uintptr_t)options);
 wr32((uintptr_t)row+0x30,1);wr32((uintptr_t)row+0x34,FP_MAX_FRAME_LIMITS+3);wr64((uintptr_t)options+8,(uintptr_t)"Auto");
 uint32_t rates[]={60,90,120};fp_port_frame_rates_configure(rates,3);fp_port_setting_set(FP_SETTING_FRAME_LIMIT,120);
 const uint32_t expected[]={20,30,40,45,60,90,120,FP_FRAME_LIMIT_CUSTOM};const unsigned listed=8;
 CPU saved=*cpu;fp_frame_options(cpu,(uintptr_t)row);assert(!memcmp(cpu,&saved,sizeof(saved)));
 assert(rd32((uintptr_t)row+0x30)==listed+1&&option_creates==listed&&!option_destroys);
 for(unsigned i=0;i<listed;++i)assert(rd32((uintptr_t)options+(i+1)*16)==expected[i]);
 assert(!strcmp((const char*)(uintptr_t)rd64((uintptr_t)options+24),"20 FPS"));
 assert(!strcmp((const char*)(uintptr_t)rd64((uintptr_t)options+listed*16+8),"@UI/Android/FrameLimitCustom"));
 fp_frame_options(cpu,(uintptr_t)row);assert(option_creates==listed&&!option_destroys&&rd32((uintptr_t)row+0x30)==listed+1);
 /* An exact limit gets its own option, next to "Custom..."; a rate of the display does not repeat. */
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,47);fp_frame_options(cpu,(uintptr_t)row);
 assert(rd32((uintptr_t)row+0x30)==listed+2&&rd32((uintptr_t)options+listed*16)==47&&rd32((uintptr_t)options+(listed+1)*16)==FP_FRAME_LIMIT_CUSTOM);
 assert(!strcmp((const char*)(uintptr_t)rd64((uintptr_t)options+listed*16+8),"47 FPS"));
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,40);fp_frame_options(cpu,(uintptr_t)row);assert(rd32((uintptr_t)row+0x30)==listed+1);
 unsigned made=option_creates,freed=option_destroys;assert(made-freed==listed);
 uint32_t many[FP_MAX_FRAME_LIMITS/3];
 for(unsigned i=0;i<FP_MAX_FRAME_LIMITS/3;++i)many[i]=400+6*i; /* rates, halves and thirds all differ */
 fp_port_frame_rates_configure(many,FP_MAX_FRAME_LIMITS/3);fp_port_setting_set(FP_SETTING_FRAME_LIMIT,15);
 fp_frame_options(cpu,(uintptr_t)row);assert(rd32((uintptr_t)row+0x30)==FP_MAX_FRAME_LIMITS+3);
 made+=FP_MAX_FRAME_LIMITS+2;freed+=listed;assert(option_creates==made&&option_destroys==freed);
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,401);
 uint32_t changed[]={60,120};fp_port_frame_rates_configure(changed,2);fp_frame_options(cpu,(uintptr_t)row);
 made+=6;freed+=FP_MAX_FRAME_LIMITS+2;
 assert(rd32((uintptr_t)row+0x30)==7&&option_creates==made&&option_destroys==freed);
 const uint32_t both[]={20,30,40,60,120,FP_FRAME_LIMIT_CUSTOM};
 for(unsigned i=0;i<6;++i)assert(rd32((uintptr_t)options+(i+1)*16)==both[i]);
 assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==120&&frostpunk_android_frame_limit()==120); /* 401 is above this display */
 assert(!strcmp((const char*)(uintptr_t)rd64((uintptr_t)options+8),"Auto"));
 for(unsigned n=0;n<100;++n)fp_frame_options(cpu,(uintptr_t)row);
 assert(option_creates==made&&option_destroys==freed&&!memcmp(cpu,&saved,sizeof(saved)));
 for(unsigned i=1;i<7;++i)free((void*)(uintptr_t)rd64((uintptr_t)options+i*16+8));
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,0);
}
/* The original steppers of a cyclic row. */
static void step_next(CPU *c){uint64_t row=c->rcx;wr32(row+0x40,(rd32(row+0x40)+1)%rd32(row+0x30));c->rcx=0;c->rsp+=8;}
static void step_previous(CPU *c){uint64_t row=c->rcx;wr32(row+0x40,(rd32(row+0x40)+rd32(row+0x30)-1)%rd32(row+0x30));c->rcx=0;c->rsp+=8;}
static void arrow(const CPU *cpu,unsigned char *widget,int next){
 CPU c=*cpu;c.rsp-=256;c.rdi=arrow_panel;c.rbx=(uintptr_t)widget;c.rcx=rd64((uintptr_t)widget+0x200);
 push64(&c,next?UINT64_C(0x1419D0BED):UINT64_C(0x1419D0BAD));fp_frame_limit_step(&c,next?step_next:step_previous);
}
static void check_frame_limit_dialog(CPU *cpu){
 static unsigned char row[0x80],options[(FP_MAX_FRAME_LIMITS+3)*16],widget[0x280],other[0x280];
 uint64_t controls[4]={(uintptr_t)other,0,(uintptr_t)widget,0},at=(uintptr_t)row;
 int64_t saved_delta=g_image_delta;int confirmed;
 wr32(at+0x20,28);wr64(at+0x28,(uintptr_t)options);wr32(at+0x30,1);wr32(at+0x34,FP_MAX_FRAME_LIMITS+3);wr64((uintptr_t)options+8,(uintptr_t)"Auto");
 wr64((uintptr_t)widget+0x200,at);wr32((uintptr_t)widget+0x1e4,77);arrow_panel=0x5150;
 uint32_t rates[]={60,120};fp_port_frame_rates_configure(rates,2);fp_port_setting_set(FP_SETTING_FRAME_LIMIT,60);
 fp_frame_options(cpu,at);fp_frame_limit_call(cpu,UINT64_C(0x141A17F50),at,60);
 static unsigned char data[0x120000]; /* 0x142980000.. holds the localization pointer and the control list */
 g_image_delta=(int64_t)((uintptr_t)data-UINT64_C(0x142980000));
 wr64(GVA(0x142983988),1234);wr64(GVA(0x142A89088),(uintptr_t)controls);wr32(GVA(0x142A89090),2);
 selects=redraws=0;
 /* Auto 20 30 40 60 120 Custom: two steps from 60 open the dialog with the limit in force. */
 arrow(cpu,widget,1);assert(!dialog_shown&&rd32(at+0x40)==5);
 arrow(cpu,widget,1);assert(dialog_shown==1&&dialog_minimum==FP_FRAME_LIMIT_MIN&&dialog_maximum==120&&dialog_value==60);
 assert(rd32(at+0x40)==6&&rd32(at+0x44)==4);
 fp_port_frame_limit_update(cpu);assert(!redraws&&rd32(at+0x40)==6); /* still open */
 frostpunk_frame_limit_answer(0);fp_port_frame_limit_update(cpu);
 assert(redraws==1&&!selects&&rd32(at+0x40)==5&&rd32(at+0x44)==4&&frostpunk_android_frame_limit()==60); /* cancelled: as before the arrow */
 frostpunk_frame_limit_answer(33);assert(frostpunk_android_frame_limit()==60); /* a late answer without a dialog */
 arrow(cpu,widget,1);assert(dialog_shown==2);frostpunk_frame_limit_answer(47);frostpunk_frame_limit_answer(0);
 assert(frostpunk_android_frame_limit()==47);fp_port_frame_limit_update(cpu);
 assert(redraws==2&&selects==1&&rd32(at+0x30)==8&&rd32(at+0x40)==6&&rd32(at+0x44)==6);
 assert(!strcmp((const char*)(uintptr_t)rd64((uintptr_t)options+6*16+8),"47 FPS"));
 fp_port_frame_limit_update(cpu);assert(redraws==2);
 /* From "Auto" to the left; a second tap before the dialog appears keeps the first position. */
 wr32(at+0x40,0);arrow(cpu,widget,0);assert(dialog_shown==3&&dialog_value==47&&rd32(at+0x40)==7);
 wr32(at+0x40,6);arrow(cpu,widget,1);assert(dialog_shown==4&&rd32(at+0x40)==7);
 frostpunk_frame_limit_answer(200);assert(frostpunk_android_frame_limit()==47); /* out of range: nothing changes */
 fp_port_frame_limit_update(cpu);assert(redraws==3&&rd32(at+0x40)==6);
 /* A rate of the display removes the exact option again. */
 arrow(cpu,widget,1);frostpunk_frame_limit_answer(120);fp_port_frame_limit_update(cpu);
 assert(rd32(at+0x30)==7&&rd32(at+0x40)==5&&rd32(at+0x44)==5&&frostpunk_android_frame_limit()==120);
 /* No dialog: the arrow has no effect.  The menu closed meanwhile: the answer counts, nothing is redrawn. */
 dialog_available=0;arrow(cpu,widget,1);assert(rd32(at+0x40)==5&&fp_port_frame_limit_answered(&confirmed)&&!confirmed);
 dialog_available=1;arrow(cpu,widget,1);unsigned drawn=redraws;wr32(GVA(0x142A89090),1);fp_port_frame_limit_update(cpu);
 frostpunk_frame_limit_answer(90);wr32(GVA(0x142A89090),2);fp_port_frame_limit_update(cpu);
 assert(redraws==drawn&&frostpunk_android_frame_limit()==90);
 assert(fp_port_frame_limit_answered(&confirmed)&&confirmed);
 for(unsigned i=1;i<rd32(at+0x30);++i)free((void*)(uintptr_t)rd64((uintptr_t)options+i*16+8));
 g_image_delta=saved_delta;fp_port_setting_set(FP_SETTING_FRAME_LIMIT,0);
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
static void write_file(const char *path,const char *text){FILE *f=fopen(path,"w");assert(f&&fputs(text,f)>=0&&!fclose(f));}
static unsigned file_has(const char *path,const char *line){
 char text[1024]={0};FILE *f=fopen(path,"r");assert(f);size_t size=fread(text,1,sizeof(text)-1,f);assert(size&&!fclose(f));return strstr(text,line)!=NULL;
}
static const char *const profile_folders[]={"AppData","AppData/11bitstudios","AppData/11bitstudios/Frostpunk"};
/* 60 for a profile in which the game has never run, Auto for an older one without a saved limit.  Leaves the
 * folder as an older profile: with config.bin, without port-settings.txt. */
static void check_default_limit(const char *folder){
 char path[256],config[256];uint32_t rates[]={60,120};fp_port_frame_rates_configure(rates,2);
 snprintf(path,sizeof(path),"%s/port-settings.txt",folder);
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==60&&frostpunk_android_frame_limit()==60);
 {char text[64]={0};FILE *f=fopen(path,"r");assert(f&&fread(text,1,sizeof(text)-1,f)==15&&!fclose(f)&&!strcmp(text,"frame_limit=60\n"));}
 for(unsigned i=0;i<3;++i){snprintf(config,sizeof(config),"%s/%s",folder,profile_folders[i]);assert(!mkdir(config,0700));}
 strcat(config,"/config.bin");write_file(config,"game");
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==60); /* second start of the new profile */
 assert(!unlink(path));fp_port_settings_load(folder); /* older profile without the file */
 assert(!fp_port_setting_get(FP_SETTING_FRAME_LIMIT)&&frostpunk_android_frame_limit()==120&&access(path,F_OK));
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,60);write_file(path,"ui_scale=150\n");fp_port_settings_load(folder); /* the file without the line */
 assert(!fp_port_setting_get(FP_SETTING_FRAME_LIMIT)&&frostpunk_android_frame_limit()==120&&fp_port_setting_get(FP_SETTING_UI_SCALE)==150);
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,60);write_file(path,"frame_limit=0\n");fp_port_settings_load(folder); /* a saved Auto */
 assert(!fp_port_setting_get(FP_SETTING_FRAME_LIMIT)&&frostpunk_android_frame_limit()==120);
 assert(!unlink(path));
}
/* A slower display clamps the limit in use, not the saved one. */
static void check_slower_display(const char *folder){
 char path[256];uint32_t fast[]={60,120},slow[]={60};snprintf(path,sizeof(path),"%s/port-settings.txt",folder);
 fp_port_frame_rates_configure(fast,2);write_file(path,"frame_limit=100\n");fp_port_settings_load(folder);
 assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==100&&frostpunk_android_frame_limit()==100);
 fp_port_frame_rates_configure(slow,1);
 uint32_t values[FP_MAX_FRAME_LIMITS+2];assert(fp_frame_limit_values(values)==4&&values[2]==60&&values[3]==FP_FRAME_LIMIT_CUSTOM);
 assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==60&&frostpunk_android_frame_limit()==60);
 fp_port_setting_set(FP_SETTING_OBJECT_HIGHLIGHT,1);assert(file_has(path,"\nframe_limit=100\n")); /* another row is saved */
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,100);assert(frostpunk_android_frame_limit()==60); /* not selectable here */
 fp_port_frame_rates_configure(fast,2);assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==100&&frostpunk_android_frame_limit()==100);
 fp_port_frame_rates_configure(slow,1);fp_port_settings_load(folder);assert(frostpunk_android_frame_limit()==60); /* a start on the slow display */
 fp_port_frame_rates_configure(fast,2);assert(frostpunk_android_frame_limit()==100);
 fp_port_frame_rates_configure(slow,1);fp_port_setting_set(FP_SETTING_FRAME_LIMIT,60); /* a new choice replaces it */
 fp_port_frame_rates_configure(fast,2);assert(frostpunk_android_frame_limit()==60&&file_has(path,"\nframe_limit=60\n"));
 assert(!unlink(path));
}
/* Rows 35 (at most 30 FPS in pause, off) and 36 (do not redraw the still city, on): the default holds for a new
 * profile, for an older one without the line, for one of the test builds with pause_optimization and for a damaged
 * value; a choice is saved at once and survives the save of another row. */
static void check_pause_row(const char *folder,uint32_t row,const char *key,uint32_t standard){
 char path[256],on[64],off[64],line[64];const uint32_t other=!standard;snprintf(path,sizeof(path),"%s/port-settings.txt",folder);
 snprintf(on,sizeof(on),"\n%s=1\n",key);snprintf(off,sizeof(off),"\n%s=0\n",key);
 fp_port_setting_set(row,other);assert(!unlink(path));fp_port_settings_load(folder);assert(fp_port_setting_get(row)==standard); /* no file */
 fp_port_setting_set(row,other);write_file(path,"ui_scale=150\nframe_limit=60\n");fp_port_settings_load(folder);
 assert(fp_port_setting_get(row)==standard&&fp_port_setting_get(FP_SETTING_UI_SCALE)==150);                       /* an older file */
 for(unsigned old=0;old<2;++old){
  fp_port_setting_set(row,other);snprintf(line,sizeof(line),"pause_optimization=%u\n",old);write_file(path,line);
  fp_port_settings_load(folder);assert(fp_port_setting_get(row)==standard);                                       /* builds f1 and f2 */
 }
 fp_port_setting_set(row,0);assert(!fp_port_setting_get(row)&&file_has(path,off)&&!file_has(path,"pause_optimization"));
 fp_port_setting_set(FP_SETTING_OBJECT_HIGHLIGHT,1);assert(file_has(path,off));
 fp_port_setting_set(row,standard);fp_port_setting_set(row,other);fp_port_setting_set(row,2);assert(fp_port_setting_get(row)==other);
 fp_port_settings_load(folder);assert(fp_port_setting_get(row)==other);                                           /* the next start */
 fp_port_setting_set(row,1);assert(fp_port_setting_get(row)==1&&file_has(path,on));
 fp_port_settings_load(folder);assert(fp_port_setting_get(row)==1);
 fp_port_setting_set(row,0);fp_port_settings_load(folder);assert(fp_port_setting_get(row)==0);
 static const char *const bad[]={"2","4294967295","-1","x",""};
 for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);++i){
  fp_port_setting_set(row,other);snprintf(line,sizeof(line),"%s=%s\n",key,bad[i]);write_file(path,line);
  fp_port_settings_load(folder);assert(fp_port_setting_get(row)==standard);
 }
 assert(!unlink(path));
}
static void check_pause_rows(const char *folder){
 const uint32_t low=FP_SETTING_PAUSE_LOW_FPS,reuse=FP_SETTING_PAUSE_CITY_REUSE,row=reuse;assert(low==35&&reuse==36);
 fp_port_setting_set(low,0);check_pause_row(folder,low,"pause_low_fps",0);
 fp_port_setting_set(low,0);check_pause_row(folder,reuse,"pause_city_reuse",1);
 /* The renderer's getter follows row 36 alone, live. */
 for(unsigned i=0;i<4;++i){
  fp_port_setting_set(low,i&1);fp_port_setting_set(reuse,i>>1);
  assert(fp_pause_city_reuse()==(int)(i>>1)&&fp_port_setting_get(row)==i>>1&&fp_port_setting_get(low)==(i&1));
 }
 char path[256];snprintf(path,sizeof(path),"%s/port-settings.txt",folder);assert(!unlink(path));
}
int main(void){
 _Alignas(16) unsigned char renderer[0x200]={0},stack[1024];
 CPU cpu={.rcx=(uintptr_t)renderer,.rsp=(uintptr_t)stack+sizeof(stack)-32};
 push64(&cpu,0);L_000140E5C1A0(&cpu);
 assert(rdss((uintptr_t)renderer+0xf4)==1.0f&&rdss((uintptr_t)renderer+0xf8)==.25f);
 /* No saved limit: 60 on any faster display, not its maximum. */
 assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==60&&frostpunk_android_frame_limit()==60);
 {uint32_t fast[]={60,120,165};fp_port_frame_rates_configure(fast,3);assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==60&&frostpunk_android_frame_limit()==60);}
 check_frame_options(&cpu);
 check_frame_limit_dialog(&cpu);
 check_output_labels(&cpu);
#ifdef _WIN32
 char folder[]="fp-settings-XXXXXX";
#elif defined(__ANDROID__)
 char folder[]="/data/local/tmp/fp-settings-XXXXXX";
#else
 char folder[]="/tmp/fp-settings-XXXXXX";
#endif
 assert(mkdtemp(folder));
 check_default_limit(folder);check_slower_display(folder);check_pause_rows(folder);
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
 assert(frostpunk_dxvk_upscaler()==3); /* SGSR 1 is the default */
 uint32_t rates[]={60,90,120};fp_port_frame_rates_configure(rates,3);
 assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==0&&frostpunk_android_frame_limit()==120);
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,45);fp_port_setting_set(FP_SETTING_FRAME_LIMIT,121);
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,FP_FRAME_LIMIT_MIN-1);fp_port_setting_set(FP_SETTING_FRAME_LIMIT,FP_FRAME_LIMIT_CUSTOM);
 assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==45&&frostpunk_android_frame_limit()==45);
 fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==45);
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,47);fp_port_settings_load(folder);assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==47);
 /* A saved "Auto" is a choice and stays the display's maximum. */
 {char kept[256];snprintf(kept,sizeof(kept),"%s/port-settings.txt",folder);FILE *l=fopen(kept,"w");assert(l);fputs("frame_limit=0\n",l);assert(!fclose(l));
  fp_port_settings_load(folder);assert(!fp_port_setting_get(FP_SETTING_FRAME_LIMIT)&&frostpunk_android_frame_limit()==120);}
 /* Values of a damaged or foreign file. A number above this display is kept for a faster one, up to 1000. */
 {char file[256];snprintf(file,sizeof(file),"%s/port-settings.txt",folder);
  const char *const bad[]={"1","14","1001","65535","4294967295","-5","x"};
  for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);++i){
   fp_port_setting_set(FP_SETTING_FRAME_LIMIT,0);FILE *l=fopen(file,"w");assert(l);fprintf(l,"frame_limit=%s\n",bad[i]);assert(!fclose(l));
   fp_port_settings_load(folder);assert(!fp_port_setting_get(FP_SETTING_FRAME_LIMIT));
  }}
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,75);
 uint32_t slower[]={60};fp_port_frame_rates_configure(slower,1);
 assert(fp_port_setting_get(FP_SETTING_FRAME_LIMIT)==60&&frostpunk_android_frame_limit()==60);
 uint32_t invalid[]={60,60};fp_port_frame_rates_configure(invalid,2);
 uint32_t actual[FP_MAX_FRAME_LIMITS];assert(fp_port_frame_rates(actual)==3&&actual[0]==20&&actual[1]==30&&actual[2]==60);
 uint32_t odd[]={24,30,100,144,165};fp_port_frame_rates_configure(odd,5); /* thirds: 8 and 10 are below the minimum */
 const uint32_t thirds[]={12,15,24,30,33,48,50,55,72,82,100,144,165};
 assert(fp_port_frame_rates(actual)==13&&!memcmp(actual,thirds,sizeof(thirds)));
 fp_port_frame_rates_configure(rates,3);fp_port_setting_set(FP_SETTING_FRAME_LIMIT,30);
 struct timespec begin,end;assert(!clock_gettime(CLOCK_MONOTONIC,&begin));
 for(unsigned i=0;i<6;++i)frostpunk_android_frame_pace();
 assert(!clock_gettime(CLOCK_MONOTONIC,&end));
 int64_t elapsed=(int64_t)(end.tv_sec-begin.tv_sec)*INT64_C(1000000000)+end.tv_nsec-begin.tv_nsec;
 assert(elapsed>=INT64_C(1000000000)*5/30);
 /* 47 FPS divides no refresh rate: frames that come 9 ms late now and then do not lower the average. */
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,47);frostpunk_android_frame_pace();assert(!clock_gettime(CLOCK_MONOTONIC,&begin));
 for(unsigned i=0;i<47;++i){if(i%5==2)usleep(30000);frostpunk_android_frame_pace();}
 assert(!clock_gettime(CLOCK_MONOTONIC,&end));
 elapsed=(int64_t)(end.tv_sec-begin.tv_sec)*INT64_C(1000000000)+end.tv_nsec-begin.tv_nsec;
 if(elapsed<INT64_C(995000000)||elapsed>INT64_C(1015000000)){fprintf(stderr,"47 FPS: 47 frames in %lld ns\n",(long long)elapsed);return 1;}
 fp_port_setting_set(FP_SETTING_FRAME_LIMIT,0);assert(frostpunk_android_frame_limit()==120);
 fp_port_setting_set(FP_SETTING_OUTPUT_SCALE,20);fp_port_setting_set(FP_SETTING_OUTPUT_SCALE,19);
 assert(fp_port_setting_get(FP_SETTING_OUTPUT_SCALE)==20);
 fp_port_setting_set(FP_SETTING_UPSCALER,3);fp_port_setting_set(FP_SETTING_UPSCALER,4);assert(frostpunk_dxvk_upscaler()==3);
 fp_port_settings_load(folder);assert(frostpunk_dxvk_upscaler()==3);frostpunk_dxvk_upscaler_failed(7);assert(frostpunk_dxvk_upscaler()==3);
 fp_port_setting_set(FP_SETTING_UPSCALER,2);fp_port_setting_set(FP_SETTING_UPSCALER,4);assert(frostpunk_dxvk_upscaler()==2);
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
 assert(!unlink(path));
 for(unsigned i=4;i--;){char entry[256];snprintf(entry,sizeof(entry),"%s/%s%s",folder,profile_folders[i<3?i:2],i<3?"":"/config.bin");assert(!remove(entry));}
 assert(!rmdir(folder));
 puts("{\"success\":true,\"model_and_building_defaults_lowest\":true,\"render_default_100\":true,\"output_default_50\":true,\"phone_and_tablet_default_200\":true,\"saved_ui_150_preserved_at_output_50\":true,\"ui_scale_range_step_10\":true,\"highlight_independent\":true,\"debug_action\":true,\"persistence\":true,\"invalid_settings\":true,\"limit_60_new_profile_only\":true,\"limit_above_display_kept\":true,\"pause_rows_defaults_and_saving\":true,\"tessellation_defaults_confirmation_cancel_persistence\":true,\"localized_warning_abi_cpu_preserved\":true}");
}
