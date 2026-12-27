/* Do not redraw the still city: collects the facts on the game thread, asks the rule (city_reuse.h) and tells the engine to
 * leave the 3D view out of this frame, the way it does itself behind the law book.  The renderer puts the last finished picture
 * of the city back before the interface is drawn (android/vulkan/lib/city_picture.cpp). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* native_worker.h */
#endif
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif
#include "city_reuse.h"
#include "gpu_kick.h"
#include "mobile_controls.h"
#include "port_settings.h"
#include "../vulkan/city_share.h"

/* 1: an empty debug.fp.city_reuse means the setting.  0: the property has to switch it on. */
#define FP_CITY_FOLLOWS_SETTING 1

static fp_city_share share;
static _Atomic uint64_t input_ns;
/* The city is left out: 1 = the next input brings it back, 2 = it is behind a full-screen menu, only the menu's end does.
 * Then the GPU gets its clock back early (gpu_kick.h), but only for somebody who touches: a camera that creeps on does not count. */
#define FP_CITY_KICK_NS UINT64_C(1000000000)
static _Atomic unsigned resting, kicks;
static void rest_over(unsigned kind) {
    if (atomic_compare_exchange_strong_explicit(&resting, &kind, 0, memory_order_acq_rel, memory_order_relaxed))
        kick_now(atomic_load_explicit(&kicks, memory_order_relaxed));
}
fp_city_share *fp_city_share_get(void) { return &share; }
static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * UINT64_C(1000000000) + (uint64_t)t.tv_nsec; }
void fp_city_input(void) { atomic_store_explicit(&input_ns, now_ns(), memory_order_relaxed); rest_over(1); }

/* debug.fp.city_reuse: 0 off, 1 on, 2 on with a log line at every change, 3 = audit: draw, and compare
 * with the picture that 1 would have shown (RDVK_CITY audit).  Controls of the tests, wrong on purpose: 8 = the
 * picture is not put back, 9 = once shown again, the city is never drawn again, 4 = the audit of 9.  Empty = the setting. */
static unsigned mode(void) {
    static unsigned polls, value;
    if (!(polls++ & 15u)) {
        value = FP_CITY_FOLLOWS_SETTING ? (unsigned)fp_pause_city_reuse() : 0u;
#ifdef __ANDROID__
        char property[PROP_VALUE_MAX] = {0};
        if (__system_property_get("debug.fp.city_reuse", property) > 0 && property[0]) value = (unsigned)atoi(property);
        unsigned times = 1; /* debug.fp.gpu_kick: how often, 60 ms apart, 0 = off; one was enough on Adreno 735 */
        if (__system_property_get("debug.fp.gpu_kick", property) > 0 && property[0]) times = (unsigned)atoi(property) & 15u;
        atomic_store_explicit(&kicks, times, memory_order_relaxed);
#endif
    }
    return value;
}

/* Game thread, once per rendered frame, right before the engine decides whether it renders the 3D view.
 * hidden: it leaves the view out itself.  1 = leave it out, the kept picture is shown. */
unsigned fp_city_leave_out(unsigned hidden) {
    static fp_city_rule rule;
    static uint32_t left_out;
    unsigned wanted = mode();
    fp_city_facts facts;
    memset(&facts, 0, sizeof(facts));
    if (wanted) fp_mobile_city_facts(&facts);
    facts.on = wanted != 0;
    facts.hidden = hidden;
    facts.input_ns = atomic_load_explicit(&input_ns, memory_order_relaxed);
    static const uint8_t settings[] = {FP_SETTING_OUTPUT_SCALE, FP_SETTING_MOBILE_EFFECTS, FP_SETTING_OBJECT_HIGHLIGHT, FP_SETTING_UI_SCALE,
                                       FP_SETTING_UPSCALER, FP_SETTING_MODEL_DETAIL, FP_SETTING_BUILDING_MODELS, FP_SETTING_TESSELLATION};
    uint64_t digest = 0;
    for (unsigned i = 0; i < sizeof(settings); ++i) digest = digest * 1099511628211ull + fp_port_setting_get(settings[i]);
    facts.state[FP_CITY_FACTS - 1] = digest;
    uint32_t presented = FP_CITY_LOAD(share.presented), want = 0;
    unsigned before = rule.reason;
    unsigned reason = fp_city_decide(&rule, &facts, now_ns(), presented, FP_CITY_LOAD(share.kept), &want);
    unsigned reuse = reason == FP_CITY_REUSE;
    static unsigned stuck;
    if (wanted != 9 && wanted != 4) stuck = 0;
    else if (stuck && facts.city && !hidden) { reuse = 1; want = stuck; }
    unsigned audit = wanted == 3 || wanted == 4;
    if (!reuse) {
        if (now_ns() - facts.input_ns < FP_CITY_KICK_NS) { rest_over(1); rest_over(2); }
        else atomic_store_explicit(&resting, 0, memory_order_relaxed);
    } else if (!audit) {
        kick_prepare();
        if (atomic_load_explicit(&input_ns, memory_order_relaxed) == facts.input_ns) atomic_store_explicit(&resting, facts.menu ? 2 : 1, memory_order_release);
    }
    if (reuse && want) {
        if (wanted == 9 || wanted == 4) stuck = want;
        if (!audit) ++left_out;
    }
    FP_CITY_STORE(share.want, want);
    uint32_t queued = rd32(GVA(FP_CITY_FRAME_QUEUED));
    FP_CITY_STORE(share.left_out[queued & 15], reuse && want && !audit && wanted != 8 ? queued + 1 : 0u);
    if (audit) {
        FP_CITY_STORE(share.audit_picture[queued & 15], reuse ? want : 0u);
        FP_CITY_STORE(share.audit_frame[queued & 15], queued + 1);
    }
    if (wanted >= 2 && before != reason)
        fprintf(stderr, "FP_CITY_REUSE %s (%s) engine=%u frame=%u picture=%u kept=%u left_out=%u restored=%u missed=%u\n", reuse ? "reusing" : "drawing",
                fp_city_reason_name[reason], queued, presented, rule.number, FP_CITY_LOAD(share.kept), left_out, FP_CITY_LOAD(share.restored), FP_CITY_LOAD(share.missed));
    return audit ? 0u : reuse;
}
