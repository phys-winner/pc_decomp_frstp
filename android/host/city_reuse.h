/* Do not redraw the still city: may the last finished picture of the 3D city be shown again in this frame?
 * Pure rule, no engine access (tests/city_reuse_fixture.c); city_reuse.c collects the facts.  When in doubt: draw. */
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
/* The picture settles after the last change: fades, exposure, animations of the interface that reach into the city. */
#define FP_CITY_SETTLE_NS UINT64_C(1000000000)
/* A touch, key or pointer can select, highlight, place, cancel or switch an overlay; its effects run on for a while. */
#define FP_CITY_INPUT_NS UINT64_C(2000000000)
/* Presented frames after a change before the renderer keeps a picture: far more than the frames in flight, so that no frame
 * from before the change can be the kept one. */
#define FP_CITY_SETTLE_FRAMES 20u
#define FP_CITY_FACTS 40
/* After a building was selected the camera creeps on for minutes, by thousandths of a pixel a frame.  The kept picture stays
 * until the view has moved by this angle since the picture settled: with the way before that, a tenth of a pixel at most. */
#define FP_CITY_VIEW_SLACK 5e-5f
#define FP_CITY_PLACES 9
#define FP_CITY_TURNS 32

enum fp_city_reason {
    FP_CITY_REUSE, FP_CITY_OFF, FP_CITY_NONE, FP_CITY_LOADING, FP_CITY_CLOCK, FP_CITY_CAMERA, FP_CITY_TOOL, FP_CITY_MAP,
    FP_CITY_SCREEN, FP_CITY_HIDDEN, FP_CITY_STATE, FP_CITY_VIEW, FP_CITY_INPUT, FP_CITY_SETTLE, FP_CITY_PICTURE, FP_CITY_REASONS
};
static const char *const fp_city_reason_name[FP_CITY_REASONS] = {
    "reuse", "off", "no city", "loading", "clock runs", "camera moves", "tool", "world map",
    "screen that needs the city", "screen hides the city", "state changed", "view moved", "input", "settling", "no picture yet"
};
typedef struct fp_city_facts {
    unsigned on;             /* the setting, or debug.fp.city_reuse */
    unsigned city;           /* a city with camera and clock, seen in this very frame */
    unsigned loading;
    unsigned clock_stopped;
    unsigned camera_busy;    /* locked, in transition, following something */
    unsigned tool;           /* construction, road or demolition tool in the hand */
    unsigned map;            /* world map */
    unsigned screen;         /* photo mode, save list, cinematic: need the city itself */
    unsigned hidden;         /* the engine itself leaves the city out behind this screen */
    unsigned menu;           /* a full-screen menu takes all input, the city is only its background */
    uint64_t input_ns;       /* last touch, key, text, pointer or focus event */
    uint64_t state[FP_CITY_FACTS]; /* everything else that changes the picture; equal = nothing changed */
    float place[FP_CITY_PLACES], reach; /* positions of the camera and its goal; distance from the camera to the goal */
    float turn[FP_CITY_TURNS];     /* rotation and projection */
} fp_city_facts;
typedef struct fp_city_rule {
    uint64_t state[FP_CITY_FACTS], changed_ns;
    float place[FP_CITY_PLACES], turn[FP_CITY_TURNS];   /* the view when it last counted as moved */
    uint32_t changed_frame, number;   /* number of the picture that belongs to this state, never 0 while it is wanted */
    unsigned reason;
} fp_city_rule;

static inline unsigned fp_city_view_moved(const fp_city_rule *rule, const fp_city_facts *f) {
    for (unsigned i = 0; i < FP_CITY_PLACES; ++i) if (!(fabsf(f->place[i] - rule->place[i]) <= FP_CITY_VIEW_SLACK * f->reach)) return 1;
    for (unsigned i = 0; i < FP_CITY_TURNS; ++i) if (!(fabsf(f->turn[i] - rule->turn[i]) <= FP_CITY_VIEW_SLACK)) return 1;
    return 0;
}
/* The rule.  `presented` = frames the renderer has presented, `kept` = number of the picture it holds.
 * Sets *want to the number of the picture the renderer is to keep (0 = none) and returns the reason to draw, or FP_CITY_REUSE. */
static inline unsigned fp_city_changed(fp_city_rule *rule, uint64_t now, uint32_t presented, unsigned reason) {
    /* The number was asked for: the next still picture is another one. */
    if (rule->reason == FP_CITY_REUSE || rule->reason == FP_CITY_PICTURE) if (!++rule->number) rule->number = 1;
    rule->changed_ns = now;
    rule->changed_frame = presented;
    return rule->reason = reason;
}
static inline unsigned fp_city_decide(fp_city_rule *rule, const fp_city_facts *f, uint64_t now, uint32_t presented, uint32_t kept, uint32_t *want) {
    unsigned reason = !f->on ? FP_CITY_OFF : !f->city ? FP_CITY_NONE : f->loading ? FP_CITY_LOADING : !f->clock_stopped ? FP_CITY_CLOCK :
        f->camera_busy ? FP_CITY_CAMERA : f->tool ? FP_CITY_TOOL : f->map ? FP_CITY_MAP : f->screen ? FP_CITY_SCREEN :
        f->hidden ? FP_CITY_HIDDEN : memcmp(rule->state, f->state, sizeof(rule->state)) ? FP_CITY_STATE : fp_city_view_moved(rule, f) ? FP_CITY_VIEW :
        !f->menu && now < f->input_ns + FP_CITY_INPUT_NS ? FP_CITY_INPUT : FP_CITY_REUSE;
    *want = 0;
    memcpy(rule->state, f->state, sizeof(rule->state));
    if (reason == FP_CITY_VIEW) { memcpy(rule->place, f->place, sizeof(rule->place)); memcpy(rule->turn, f->turn, sizeof(rule->turn)); }
    if (reason || !rule->number) return fp_city_changed(rule, now, presented, reason ? reason : FP_CITY_SETTLE);
    if (now - rule->changed_ns < FP_CITY_SETTLE_NS || presented - rule->changed_frame < FP_CITY_SETTLE_FRAMES)
        return rule->reason = FP_CITY_SETTLE;
    *want = rule->number;
    return rule->reason = kept == rule->number ? FP_CITY_REUSE : FP_CITY_PICTURE;
}
/* mobile_controls.c: what it knows of the game; the caller has cleared the structure. */
void fp_mobile_city_facts(fp_city_facts *facts);
