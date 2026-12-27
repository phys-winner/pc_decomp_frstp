#define PORT_ADPF_IMPLEMENTATION
#include "port_adpf.h"
#define _GNU_SOURCE
#include "port_settings.h"
#include "frame_idle.h"
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

/* Percent of the Android surface; applied through the game's graphics transaction. */
static const uint32_t output_scales[] = {20, 30, 40, 50, 60, 67, 75, 80, 90, 100};
static char settings_path[PATH_MAX];
static pthread_mutex_t save_mutex = PTHREAD_MUTEX_INITIALIZER;
static _Atomic uint32_t output_scale = 50, mobile_effects = 1;
static _Atomic uint32_t switch_graphics = 1;
static _Atomic uint32_t object_highlight = 1, ui_scale = 200, debug_menu = 0;
static _Atomic uint32_t upscaler = 3; /* SGSR 1; a saved choice wins */
static _Atomic uint32_t switch_ui = 1, switch_ui_active;
/* 0 = Auto, the display's maximum: a 120-165 Hz phone then draws even the menu at that rate, at about twice
 * the power of 60 FPS. A new profile starts at 60, an older one without a saved limit keeps Auto.
 * The stored value may exceed the present display's maximum; only the limit in use is clamped to it. */
#define DEFAULT_FRAME_LIMIT 60u
#define DISPLAY_RATE_MAX 1000u
static _Atomic uint32_t frame_limit=DEFAULT_FRAME_LIMIT,display_limit=60;
static _Atomic uint32_t model_detail = 5;
/* 0 until port-settings.txt contains building_quality. The menu still shows the step that matches
 * the meshes already in use, so the row is not a second hidden default. */
static int building_quality_chosen;
static _Atomic uint32_t building_quality = 0;
static int free_building_chosen;
static _Atomic uint32_t free_building = 1;
static _Atomic uint32_t tessellation = 1, tessellation_pending;
static _Atomic uint32_t pause_low_fps;
static _Atomic uint32_t pause_city_reuse = 1;
static _Atomic uint32_t output_native_w, output_native_h;
static uint32_t frame_rates[FP_MAX_FRAME_LIMITS]={30,60},frame_rate_count=2;
static pthread_mutex_t rates_mutex=PTHREAD_MUTEX_INITIALIZER;
extern void frostpunk_android_request_frame_rate(uint32_t) __attribute__((weak));

uint32_t fp_port_frame_rates(uint32_t rates[FP_MAX_FRAME_LIMITS]){
    pthread_mutex_lock(&rates_mutex);uint32_t count=frame_rate_count;
    memcpy(rates,frame_rates,count*sizeof(uint32_t));pthread_mutex_unlock(&rates_mutex);return count;
}
static int valid_frame_rate(uint32_t value){
    if(!value||(value>=FP_FRAME_LIMIT_MIN&&value<=atomic_load(&display_limit)))return 1;
    for(uint32_t i=0;i<frame_rate_count;++i)if(frame_rates[i]==value)return 1;
    return 0;
}
static int set_frame_rate(uint32_t value){
    pthread_mutex_lock(&rates_mutex);
    int valid=valid_frame_rate(value);
    if(valid)atomic_store(&frame_limit,value);
    pthread_mutex_unlock(&rates_mutex);
    return valid;
}
/* From the file: a limit chosen on a faster display is kept, so that it comes back together with that display. */
static void load_frame_rate(uint32_t value){
    if(value>=FP_FRAME_LIMIT_MIN&&value<=DISPLAY_RATE_MAX)atomic_store(&frame_limit,value);
    else set_frame_rate(value);
}
/* The limit in use on this display; 0 = Auto. */
static uint32_t shown_frame_limit(void){
    uint32_t limit=atomic_load(&frame_limit),maximum=atomic_load(&display_limit);return limit>maximum?maximum:limit;
}
static int compare_frame_rates(const void *a,const void *b){
    return (int)*(const uint32_t*)a-(int)*(const uint32_t*)b;
}
void fp_port_frame_rates_configure(const uint32_t *rates,uint32_t count){
    if(!rates||!count||count>FP_MAX_FRAME_LIMITS/3)return;
    for(uint32_t i=0;i<count;++i)if(!rates[i]||rates[i]>DISPLAY_RATE_MAX||(i&&rates[i]<=rates[i-1]))return;
    uint32_t limits[FP_MAX_FRAME_LIMITS],length=0;
    for(uint32_t i=0;i<count;++i){
        limits[length++]=rates[i];
        if(rates[i]>1)limits[length++]=rates[i]/2;
        uint32_t third=(rates[i]+1)/3; /* nearest */
        if(third>=FP_FRAME_LIMIT_MIN)limits[length++]=third;
    }
    qsort(limits,length,sizeof(limits[0]),compare_frame_rates);
    pthread_mutex_lock(&rates_mutex);
    frame_rate_count=0;
    for(uint32_t i=0;i<length;++i)
        if(!i||limits[i]!=limits[i-1])frame_rates[frame_rate_count++]=limits[i];
    atomic_store(&display_limit,rates[count-1]);
    pthread_mutex_unlock(&rates_mutex);
}
void fp_port_frame_limit_range(uint32_t *minimum,uint32_t *maximum){
    *maximum=atomic_load(&display_limit);
    *minimum=*maximum<FP_FRAME_LIMIT_MIN?*maximum:FP_FRAME_LIMIT_MIN;
}
/* 0 no dialog, 1 open, 2 cancelled, 3 confirmed. */
static _Atomic uint32_t frame_limit_dialog;
void fp_port_frame_limit_opened(void){atomic_store(&frame_limit_dialog,1);}
int fp_port_frame_limit_answered(int *confirmed){
    uint32_t state=atomic_load(&frame_limit_dialog);
    if(state<2||!atomic_compare_exchange_strong(&frame_limit_dialog,&state,0))return 0;
    *confirmed=state==3;return 1;
}
__attribute__((visibility("default"))) void frostpunk_frame_limit_answer(uint32_t value){
    if(atomic_load(&frame_limit_dialog)!=1)return;
    if(value)fp_port_setting_set(FP_SETTING_FRAME_LIMIT,value);
    atomic_store(&frame_limit_dialog,value&&atomic_load(&frame_limit)==value?3:2);
}
__attribute__((visibility("default"))) uint32_t frostpunk_android_frame_limit(void){
    uint32_t limit=shown_frame_limit();return limit?limit:atomic_load(&display_limit);
}
/* debug.fp.set=ID=VALUE applies one port row from the render thread. Empty does nothing.
 * Output resolution and mobile post-processing also need the graphics transaction, which the
 * runtime hook performs; every other row is complete in fp_port_setting_set. */
extern void fp_port_debug_apply(void) __attribute__((weak));
extern unsigned fp_mobile_picture_still(void) __attribute__((weak));
static _Atomic uint64_t frame_activity_ns;
static _Atomic uint64_t frame_idle_ns; /* the idle interval in force, 0: full rate */
static uint64_t frame_clock_ns(void){
    struct timespec now;return clock_gettime(CLOCK_MONOTONIC,&now)?0:(uint64_t)now.tv_sec*UINT64_C(1000000000)+(uint64_t)now.tv_nsec;
}
/* Input of any kind (any thread): the next interval already has the full rate again. */
void fp_frame_activity(void){atomic_store_explicit(&frame_activity_ns,frame_clock_ns(),memory_order_relaxed);}
_Atomic uint32_t fp_frame_idle_off; /* debug.fp.frame_idle=0, live: for measurements */
/* Row 35 or the property: every picture at the limit, exactly as without an idle rate. */
static int frame_idle_allowed(void){
    return atomic_load_explicit(&pause_low_fps,memory_order_relaxed)&&!atomic_load_explicit(&fp_frame_idle_off,memory_order_relaxed);
}
__attribute__((visibility("default"))) int fp_pause_city_reuse(void){return (int)atomic_load_explicit(&pause_city_reuse,memory_order_relaxed);}
static uint64_t frame_interval(uint32_t hz,uint64_t now){
    if(!frame_idle_allowed()||!fp_mobile_picture_still)return fp_rate_interval_ns(hz);
    if(!fp_mobile_picture_still())atomic_store_explicit(&frame_activity_ns,now,memory_order_relaxed);
    return fp_frame_interval_ns(hz,now,atomic_load_explicit(&frame_activity_ns,memory_order_relaxed));
}
/* The rate the pacer holds right now: the limit, or the idle rate. */
__attribute__((visibility("default"))) uint32_t frostpunk_android_frame_target(void){
    uint64_t idle=atomic_load_explicit(&frame_idle_ns,memory_order_relaxed);
    return idle?(uint32_t)((UINT64_C(1000000000)+idle/2)/idle):frostpunk_android_frame_limit();
}
void frostpunk_android_frame_pace(void){
    static _Thread_local uint64_t deadline;
    static _Thread_local uint32_t previous;
    static unsigned debug_tick;
    if(fp_port_debug_apply && !(debug_tick++ & 31u)) fp_port_debug_apply();
    int saved_errno=errno;uint32_t hz=frostpunk_android_frame_limit();struct timespec now;
    if(clock_gettime(CLOCK_MONOTONIC,&now)){errno=saved_errno;return;}
    uint64_t ns=(uint64_t)now.tv_sec*UINT64_C(1000000000)+(uint64_t)now.tv_nsec;
    uint64_t interval=fp_rate_interval_ns(hz),frame=frame_interval(hz,ns),idle=frame>interval?frame:0;
    /* Absolute deadlines hold the average of any limit, also one that divides no refresh rate.  A frame up
     * to one interval late is made up for by the next ones; after a longer stall the schedule restarts. */
    if(atomic_load_explicit(&frame_idle_ns,memory_order_relaxed)!=idle)
        fprintf(stderr,"FP_FRAME_IDLE rate=%u limit=%u\n",(unsigned)((UINT64_C(1000000000)+frame/2)/frame),hz);
    atomic_store_explicit(&frame_idle_ns,idle,memory_order_relaxed);
    if(hz!=previous||!deadline||ns>deadline+frame+interval)deadline=ns;
    /* An idle frame waits one interval of the limit at a time: input ends the wait at the next one. */
    else for(uint64_t end=deadline+frame;deadline<end;){
        deadline=end-deadline>interval?deadline+interval:end;
        if(deadline<=ns)continue;
        struct timespec target={.tv_sec=(time_t)(deadline/UINT64_C(1000000000)),.tv_nsec=(long)(deadline%UINT64_C(1000000000))};
        int status;do{status=clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&target,NULL);}while(status==EINTR);
        if(status){deadline=0;break;}
        if(deadline<end&&frame_interval(hz,frame_clock_ns())==interval)break;
    }
    previous=hz;errno=saved_errno;
}

static int valid_scale(uint32_t value) {
    for (size_t i = 0; i < sizeof(output_scales) / sizeof(output_scales[0]); ++i)
        if (value == output_scales[i]) return 1;
    return 0;
}

void fp_output_display_size(uint32_t width, uint32_t height) {
    if (width < 2 || height < 2 || width > 16384 || height > 16384) return;
    atomic_store(&output_native_w, width);
    atomic_store(&output_native_h, height);
}

int fp_output_resolution_label(uint32_t percent, char *text, size_t text_n) {
    uint32_t width, height, out_w, out_h;
    int wrote;
    if (!text || text_n < 8 || !valid_scale(percent)) return 0;
    width = atomic_load(&output_native_w);
    height = atomic_load(&output_native_h);
    if (width < 2 || height < 2) return 0;
    out_w = (width * percent / 100u) & ~1u;
    out_h = (height * percent / 100u) & ~1u;
    if (out_w < 2 || out_h < 2) return 0;
    wrote = snprintf(text, text_n, "%ux%u (%u%%)", out_w, out_h, percent);
    return wrote > 0 && (size_t)wrote < text_n;
}

/* Same rungs as the graphics quality rows: Ultra low, Low, Medium, High, Very high.
 * Ultra low is the default mobile mesh budget when model detail is Auto. */
static int building_mesh_level(uint32_t quality) {
    static const int levels[] = {5, 4, 3, 2, 1};
    return quality < 5 ? levels[quality] : 3;
}

static uint32_t building_quality_shown(void) {
    uint32_t model;
    if (building_quality_chosen) return atomic_load(&building_quality);
    model = atomic_load(&model_detail);
    if (model >= 1 && model <= 5) return 5u - model;
    if (!atomic_load(&mobile_effects) || frostpunk_mobile_graphics_pc(FP_GFX_BUILDINGS)) return 4;
    return 0;
}

static void apply_meshes(void) {
    if (building_quality_chosen) frostpunk_geometry_detail(building_mesh_level(atomic_load(&building_quality)));
    else {
        int level = (int)atomic_load(&model_detail);
        if (!level && atomic_load(&mobile_effects) && !frostpunk_mobile_graphics_pc(FP_GFX_BUILDINGS))
            level = building_mesh_level(0);
        frostpunk_geometry_detail(level);
    }
}

static int resource_available(const char *name) {
    const char *value = getenv(name);
    return !value || strcmp(value, "0");
}

/* auto: under 5 GiB minimal, under 7 GiB reduced. The cap stays in memory; load does not save. */
static void apply_memory_mode(void) {
#if defined(__ANDROID__)
    const char *requested = getenv("PORT_OPTION_MEMORY");
    const char *mode = requested && requested[0] ? requested : "auto";
    if (!strcmp(mode, "auto")) {
        unsigned long total_kb = 0;
        FILE *mem = fopen("/proc/meminfo", "re");
        if (mem) {
            char line[96];
            while (fgets(line, sizeof(line), mem))
                if (sscanf(line, "MemTotal: %lu", &total_kb) == 1) break;
            fclose(mem);
        }
        mode = total_kb && total_kb < 5ul * 1024ul * 1024ul ? "minimal"
             : total_kb && total_kb < 7ul * 1024ul * 1024ul ? "reduced" : "normal";
        setenv("PORT_OPTION_MEMORY", mode, 1);
    }
    fprintf(stderr, "FP_MEMORY_MODE %s\n", mode);
    if (strcmp(mode, "reduced") && strcmp(mode, "minimal")) return;
    {
        uint32_t cap = !strcmp(mode, "minimal") ? 20u : 30u;
        uint32_t scale = atomic_load(&output_scale);
        if (scale > cap) atomic_store(&output_scale, cap);
    }
    setenv("PORT_OPTION_SWITCH_GRAPHICS", "1", 1);
    atomic_store(&switch_graphics, 1);
    setenv("PORT_OPTION_SNOW", "switch", 1);
    setenv("PORT_OPTION_BUILDINGS", "switch", 1);
    setenv("PORT_OPTION_TEXTURES", "switch", 1);
    setenv("PORT_OPTION_SHADOWS", "switch", 1);
    setenv("PORT_OPTION_EFFECTS", "switch", 1);
    atomic_store(&upscaler, 0);
    if (!getenv("DXVK_CONFIG"))
        setenv("DXVK_CONFIG", "dxgi.maxFrameLatency = 1;dxvk.numCompilerThreads = 1", 0);
    {
        /* Under 6 GiB a developed city still filled the DXVK heap after one extra mip.
         * 256 is the longest edge of world textures; 6–7 GiB keeps the 512 edge. */
        unsigned long total_kb = 0;
        FILE *mem = fopen("/proc/meminfo", "re");
        if (mem) {
            char line[96];
            while (fgets(line, sizeof(line), mem))
                if (sscanf(line, "MemTotal: %lu", &total_kb) == 1) break;
            fclose(mem);
        }
        const char *edge = !strcmp(mode, "minimal") || (total_kb && total_kb < 6ul * 1024ul * 1024ul) ? "256" : "512";
        setenv("PORT_OPTION_TEXTURE_LIMIT", edge, 1);
        fprintf(stderr, "FP_MEMORY_BUDGET textures=%s\n", edge);
    }
#endif
}

/* The game's own settings file. The engine creates it during its first run, later than this check, and
 * the port never writes it; a profile moved from an older installation brings its own
 * (fp_graphics_first_run_defaults uses the same sign). */
static int new_profile(const char *directory) {
    char path[PATH_MAX];
    int size = snprintf(path, sizeof(path), "%s/AppData/11bitstudios/Frostpunk/config.bin", directory);
    return size > 0 && (size_t)size < sizeof(path) && access(path, F_OK) && errno == ENOENT;
}
/* Stored at once: at the next start the profile is no longer new. Only this line, so that the other rows
 * keep following their defaults. */
static void save_default_frame_limit(void) {
    FILE *file = fopen(settings_path, "wxe");
    int ok = file && fprintf(file, "frame_limit=%u\n", DEFAULT_FRAME_LIMIT) > 0;
    if (file && fclose(file)) ok = 0;
    if (ok) return;
    fprintf(stderr, "FP_PORT_SETTINGS save_failed errno=%d\n", errno);
    if (file) unlink(settings_path);
}

void fp_port_settings_load(const char *directory) {
    const char *driver = getenv("FROSTPUNK_VULKAN_DRIVER");
    atomic_store(&tessellation, !driver || (strcmp(driver,"panvk") && strcmp(driver,"turnip") && strcmp(driver,"radv")));
    atomic_store(&tessellation_pending, 0);
    atomic_store(&pause_low_fps, 0);
    atomic_store(&pause_city_reuse, 1);
    atomic_store(&debug_menu, 0);
    const char *graphics = getenv("PORT_OPTION_SWITCH_GRAPHICS");
    atomic_store(&switch_graphics, !graphics || strcmp(graphics, "0"));
    /* The Switch interface is opt-in since 2026-11-14.  Earlier builds wrote "switch_ui=1" with every
     * save even when nobody chose it, so that key is ignored; a choice is stored as switch_interface. */
    atomic_store(&switch_ui, 0);
    atomic_store(&switch_ui_active, 0);
    building_quality_chosen = 0;
    free_building_chosen = 0;
    atomic_store(&free_building, 1);
    atomic_store(&model_detail, 5);
    /* The initial 50% output needs a 200% interface on phones and tablets. */
    atomic_store(&ui_scale, resource_available("FROSTPUNK_PORT_DATA") ? 200 : 100);
    int size = directory ? snprintf(settings_path, sizeof(settings_path), "%s/port-settings.txt", directory) : -1;
    if (size < 0 || (size_t)size >= sizeof(settings_path)) { settings_path[0] = 0; apply_memory_mode(); apply_meshes(); return; }
    FILE *file = fopen(settings_path, "re");
    if (!file) {
        int fresh = errno == ENOENT && new_profile(directory);
        atomic_store(&frame_limit, fresh ? DEFAULT_FRAME_LIMIT : 0);
        if (fresh) save_default_frame_limit();
        apply_memory_mode(); apply_meshes(); return;
    }
    atomic_store(&frame_limit, 0); /* a file without the line is older than the default */
    char line[128];
    unsigned value;
    while (fgets(line, sizeof(line), file)) {
        if (sscanf(line, "output_scale=%u", &value) == 1 && valid_scale(value)) atomic_store(&output_scale, value);
        else if (sscanf(line, "mobile_effects=%u", &value) == 1 && value <= 1) atomic_store(&mobile_effects, value);
        else if (sscanf(line, "object_highlight=%u", &value) == 1 && value <= 1) atomic_store(&object_highlight, value);
        else if (sscanf(line, "ui_scale=%u", &value) == 1 && value >= 100 && value <= 200 && value % 10 == 0) atomic_store(&ui_scale, value);
        else if (sscanf(line, "debug_menu=%u", &value) == 1 && value <= 1) atomic_store(&debug_menu, value);
        else if (sscanf(line, "upscaler=%u", &value) == 1 && value <= 3) atomic_store(&upscaler, value);
        else if (sscanf(line, "frame_limit=%u", &value) == 1) load_frame_rate(value);
        else if (sscanf(line, "switch_interface=%u", &value) == 1 && value <= 1) atomic_store(&switch_ui, value);
        else if (sscanf(line, "tessellation=%u", &value) == 1 && value <= 1) atomic_store(&tessellation, value);
        /* "pause_optimization" of two test builds had the other default and is not read. */
        else if (sscanf(line, "pause_low_fps=%u", &value) == 1 && value <= 1) atomic_store(&pause_low_fps, value);
        else if (sscanf(line, "pause_city_reuse=%u", &value) == 1 && value <= 1) atomic_store(&pause_city_reuse, value);
        else if (sscanf(line, "model_detail=%u", &value) == 1 && value <= 5) atomic_store(&model_detail, value);
        else if (sscanf(line, "building_quality=%u", &value) == 1 && value <= 4) {
            atomic_store(&building_quality, value);
            building_quality_chosen = 1;
        }
        else if (sscanf(line, "free_building=%u", &value) == 1 && value <= 1) {
            atomic_store(&free_building, value);
            free_building_chosen = 1;
        }
    }
    fclose(file);
    if (!resource_available("FROSTPUNK_PORT_DATA")) atomic_store(&ui_scale, 100);
    if (!resource_available("FROSTPUNK_SWITCH_DATA")) atomic_store(&switch_ui, 0);
    atomic_store(&switch_ui_active, atomic_load(&switch_ui));
    apply_memory_mode();
    apply_meshes();
}

static void save(void) {
    char temporary[PATH_MAX + 8];
    if (!settings_path[0] || snprintf(temporary, sizeof(temporary), "%s.tmp", settings_path) >= (int)sizeof(temporary)) return;
    pthread_mutex_lock(&save_mutex);
    FILE *file = fopen(temporary, "we");
    int ok = file != NULL;
    if (ok) {
        ok = fprintf(file, "output_scale=%u\nmobile_effects=%u\nobject_highlight=%u\nui_scale=%u\ndebug_menu=%u\nupscaler=%u\nframe_limit=%u\nswitch_interface=%u\nmodel_detail=%u\n",
                     (unsigned)atomic_load(&output_scale), (unsigned)atomic_load(&mobile_effects),
                     (unsigned)atomic_load(&object_highlight), (unsigned)atomic_load(&ui_scale),
                     (unsigned)atomic_load(&debug_menu),
                     (unsigned)atomic_load(&upscaler),(unsigned)atomic_load(&frame_limit),
                     (unsigned)atomic_load(&switch_ui), (unsigned)atomic_load(&model_detail)) > 0;
        if (ok && building_quality_chosen)
            ok = fprintf(file, "building_quality=%u\n", (unsigned)atomic_load(&building_quality)) > 0;
        if (ok && free_building_chosen)
            ok = fprintf(file, "free_building=%u\n", (unsigned)atomic_load(&free_building)) > 0;
        if (ok) ok = fprintf(file, "tessellation=%u\npause_low_fps=%u\npause_city_reuse=%u\n", (unsigned)atomic_load(&tessellation),
                             (unsigned)atomic_load(&pause_low_fps), (unsigned)atomic_load(&pause_city_reuse)) > 0;
        ok = fflush(file) == 0 && ok;
        ok = fsync(fileno(file)) == 0 && ok;
        ok = fclose(file) == 0 && ok;
    }
    if (!ok || rename(temporary, settings_path)) {
        fprintf(stderr, "FP_PORT_SETTINGS save_failed errno=%d\n", errno);
        unlink(temporary);
    }
    pthread_mutex_unlock(&save_mutex);
}

uint32_t fp_port_setting_get(uint32_t id) {
    if (id == FP_SETTING_OUTPUT_SCALE) return atomic_load(&output_scale);
    if (id == FP_SETTING_MOBILE_EFFECTS) return atomic_load(&mobile_effects);
    if (id == FP_SETTING_OBJECT_HIGHLIGHT) return atomic_load(&object_highlight);
    if (id == FP_SETTING_UI_SCALE) return atomic_load(&ui_scale);
    if (id == FP_SETTING_DEBUG_MENU) return atomic_load(&debug_menu);
    if (id == FP_SETTING_UPSCALER) return atomic_load(&upscaler);
    if (id == FP_SETTING_FRAME_LIMIT) return shown_frame_limit();
    if (id == FP_SETTING_SWITCH_UI) return atomic_load(&switch_ui);
    if (id == FP_SETTING_MODEL_DETAIL) return atomic_load(&model_detail);
    if (id == FP_SETTING_BUILDING_MODELS) return building_quality_shown();
    if (id == FP_SETTING_FREE_BUILDING) return atomic_load(&free_building);
    if (id == FP_SETTING_TESSELLATION) return atomic_load(&tessellation);
    if (id == FP_SETTING_PAUSE_LOW_FPS) return atomic_load(&pause_low_fps);
    if (id == FP_SETTING_PAUSE_CITY_REUSE) return atomic_load(&pause_city_reuse);
    return 0;
}

int fp_port_free_building_pending(void) { return !free_building_chosen; }

int fp_port_tessellation_pending(void) { return atomic_load(&tessellation_pending); }

static void tessellation_changed(void) {
    const char *driver=getenv("FROSTPUNK_VULKAN_DRIVER");
    fprintf(stderr,"FP_TESSELLATION row=%u driver=%s change=1 restart=1\n",
            (unsigned)atomic_load(&tessellation),driver?driver:"system");
    save();
}

__attribute__((visibility("default"))) void frostpunk_tessellation_answer(int confirmed) {
    if (!atomic_exchange(&tessellation_pending,0) || !confirmed) return;
    atomic_store(&tessellation,1);
    tessellation_changed();
}

void fp_port_setting_set(uint32_t id, uint32_t value) {
    if (id == FP_SETTING_TESSELLATION && value <= 1) {
        if (value && !atomic_load(&tessellation)) {
            atomic_store(&tessellation_pending,1);
            return;
        }
        atomic_store(&tessellation_pending,0);
        if (atomic_exchange(&tessellation,value) != value) tessellation_changed();
        return;
    }
    if (id == FP_SETTING_UI_SCALE && value > 100 && !resource_available("FROSTPUNK_PORT_DATA")) value = 100;
    if (id == FP_SETTING_SWITCH_UI && value && !resource_available("FROSTPUNK_SWITCH_DATA")) value = 0;
    if (id == FP_SETTING_OUTPUT_SCALE && valid_scale(value)) atomic_store(&output_scale, value);
    else if (id == FP_SETTING_MOBILE_EFFECTS && value <= 1) atomic_store(&mobile_effects, value);
    else if (id == FP_SETTING_OBJECT_HIGHLIGHT && value <= 1) atomic_store(&object_highlight, value);
    else if (id == FP_SETTING_UI_SCALE && value >= 100 && value <= 200 && value % 10 == 0) atomic_store(&ui_scale, value);
    else if (id == FP_SETTING_DEBUG_MENU && value <= 1) {
        atomic_store(&debug_menu, value);
    }
    /* The translated setter opens help with the game's active localization. */
    else if (id == FP_SETTING_GESTURE_HELP && value <= 1) return;
    else if (id == FP_SETTING_UPSCALER && value <= 3) atomic_store(&upscaler, value);
    else if (id == FP_SETTING_PAUSE_LOW_FPS && value <= 1) atomic_store(&pause_low_fps, value);
    else if (id == FP_SETTING_PAUSE_CITY_REUSE && value <= 1) atomic_store(&pause_city_reuse, value);
    else if (id == FP_SETTING_SWITCH_UI && value <= 1) atomic_store(&switch_ui, value);
    else if (id == FP_SETTING_FRAME_LIMIT && set_frame_rate(value)){
        if(frostpunk_android_request_frame_rate)frostpunk_android_request_frame_rate(frostpunk_android_frame_limit());
    }
    else if (id == FP_SETTING_MODEL_DETAIL && value <= 5) {
        atomic_store(&model_detail, value);
        building_quality_chosen = 0;
    }
    else if (id == FP_SETTING_BUILDING_MODELS && value <= 4) {
        atomic_store(&building_quality, value);
        building_quality_chosen = 1;
    }
    else if (id == FP_SETTING_FREE_BUILDING && value <= 1) {
        atomic_store(&free_building, value);
        free_building_chosen = 1;
    }
    else { fprintf(stderr, "FP_PORT_SETTINGS rejected id=%u value=%u\n", id, value); return; }
    fprintf(stderr, "FP_PORT_SETTINGS set id=%u value=%u\n", id, value);
    if (id == FP_SETTING_MODEL_DETAIL || id == FP_SETTING_BUILDING_MODELS || id == FP_SETTING_MOBILE_EFFECTS) apply_meshes();
    save();
}

/* The bridge replaces this. Host tests keep the stored value and do not rewrite meshes. */
__attribute__((weak)) void frostpunk_geometry_detail(int level) { (void)level; }

__attribute__((visibility("default"))) int frostpunk_switch_ui(void) {
    return (int)atomic_load(&switch_ui_active);
}

__attribute__((visibility("default"))) int frostpunk_mobile_graphics_pc(unsigned group) {
    static const char *const keys[FP_GFX_COUNT] = {"PORT_OPTION_SNOW", "PORT_OPTION_BUILDINGS", "PORT_OPTION_TEXTURES",
                                                   "PORT_OPTION_SHADOWS", "PORT_OPTION_EFFECTS"};
    static const unsigned char defaults[FP_GFX_COUNT] = {1, 0, 0, 0, 0};
    static _Atomic int cached[FP_GFX_COUNT] = {-1, -1, -1, -1, -1};
    if (group >= FP_GFX_COUNT) return 0;
    if (!atomic_load(&switch_graphics)) return 1;
    {
        const char *memory = getenv("PORT_OPTION_MEMORY");
        if (memory && (!strcmp(memory, "reduced") || !strcmp(memory, "minimal"))) return 0;
    }
    int value = atomic_load_explicit(&cached[group], memory_order_relaxed);
    if (value < 0) {
        const char *text = getenv(keys[group]);
        value = text && !strcmp(text, "pc") ? 1 : text && !strcmp(text, "switch") ? 0 : defaults[group];
        atomic_store_explicit(&cached[group], value, memory_order_relaxed);
        fprintf(stderr, "FP_GRAPHICS_GROUP %s=%s\n", keys[group] + 12, value ? "pc" : "switch");
    }
    return value;
}

__attribute__((visibility("default"))) int frostpunk_mobile_graphics_reduced(unsigned group) {
    return atomic_load(&switch_graphics) && atomic_load(&mobile_effects) && !frostpunk_mobile_graphics_pc(group);
}

__attribute__((visibility("default"))) int frostpunk_dxvk_mobile_effects(void) {
    return (int)(atomic_load(&mobile_effects) && atomic_load(&switch_graphics));
}

__attribute__((visibility("default"))) int frostpunk_dxvk_upscaler(void) {
    return (int)atomic_load(&upscaler);
}

__attribute__((visibility("default"))) void frostpunk_dxvk_upscaler_failed(uint32_t error) {
    uint32_t expected = 2;
    if (!atomic_compare_exchange_strong(&upscaler, &expected, 1)) return;
    fprintf(stderr, "FP_PORT_SETTINGS fsr3_failed=%u fallback=FSR1\n", error);
    save();
}

__attribute__((visibility("default"))) int frostpunk_dxvk_object_highlight(void) {
    return (int)atomic_load(&object_highlight);
}
