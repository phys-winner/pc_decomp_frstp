/* The rule "may the city be reused in this frame" (android/host/city_reuse.h) against a model of the game and the renderer.
 * The model counts versions of the city: every change of the picture is a new version.  The renderer runs LATE frames behind the
 * game thread, keeps the version it is asked for and shows it in frames without the city.  No frame may show a wrong version. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "city_reuse.h"
#define MS UINT64_C(1000000)
#define FRAME (16 * MS)
#define LATE 3
#define REACH 40.0f

static fp_city_rule rule;
static fp_city_facts now_facts;
static uint64_t now = 100000 * MS;
static uint32_t presented, kept, want, version = 1, kept_version, frames, reused;
static struct { uint32_t version, want; unsigned reuse; float x, turn; } queue[LATE];
static float kept_x, kept_turn;
static const char *what = "start";
static void fail(const char *why) { printf("FAIL %s: %s (frame %u)\n", what, why, frames); exit(1); }
/* One frame of the game thread, and the renderer's frame from LATE frames ago. */
static unsigned frame(void) {
    unsigned reason = fp_city_decide(&rule, &now_facts, now, presented, kept, &want), at = frames % LATE;
    if (frames >= LATE) {
        if (queue[at].reuse) { if (!kept_version) fail("nothing kept"); if (kept_version != queue[at].version) fail("old picture shown");
            /* 1.65e-3 is one pixel of 1390, seen from the camera. */
            if (fabsf(queue[at].x - kept_x) > REACH * 1.7e-4f || fabsf(queue[at].turn - kept_turn) > 1.7e-4f) fail("the view is off by a tenth of a pixel"); }
        else if (want && want != kept) { kept_version = queue[at].version; kept = want; kept_x = queue[at].x; kept_turn = queue[at].turn; }
        ++presented;
    }
    queue[at].version = version; queue[at].want = want; queue[at].reuse = reason == FP_CITY_REUSE;
    queue[at].x = now_facts.place[0]; queue[at].turn = now_facts.turn[0];
    if (reason == FP_CITY_REUSE && !want) fail("reuse without a picture");
    reused += reason == FP_CITY_REUSE;
    ++frames; now += FRAME;
    return reason;
}
static void run(unsigned ms) { for (uint64_t end = now + ms * MS; now < end;) frame(); }
/* A paused city that has been left alone: it must be reused, otherwise the test proves nothing. */
static void rest(const char *name) {
    what = name;
    memset(&now_facts, 0, sizeof(now_facts));
    now_facts.on = now_facts.city = now_facts.clock_stopped = 1;
    now_facts.state[0] = 7; now_facts.reach = REACH; now_facts.place[0] = 100;
    now_facts.input_ns = now > 10000 * MS ? now - 10000 * MS : 0;
    run(4000);
    if (frame() != FP_CITY_REUSE) fail("a still city is not reused");
}
static void moving(unsigned ms) { for (uint64_t end = now + ms * MS; now < end;) { ++version; frame(); } }
static void input(void) { now_facts.input_ns = now; }

int main(void) {
    rest("quiet pause");
    reused = 0; run(5000); if (reused < 5000 / 17) fail("quiet pause is drawn");

    rest("clock starts"); now_facts.clock_stopped = 0; moving(500);
    now_facts.clock_stopped = 1; moving(16); run(3000);
    rest("camera moves"); for (unsigned i = 0; i < 40; ++i) { now_facts.place[8] += 0.05f; ++version; frame(); } run(3000);
    rest("camera turns"); for (unsigned i = 0; i < 40; ++i) { now_facts.turn[FP_CITY_TURNS - 1] += 0.001f; ++version; frame(); } run(3000);
    rest("camera without a number"); now_facts.place[1] = NAN; if (frame() == FP_CITY_REUSE) fail("reused"); run(100);
    rest("camera creeps on"); reused = 0; for (unsigned i = 0; i < 6000; ++i) { now_facts.place[0] += 8e-6f; frame(); }
    if (reused < 3000) fail("a creeping camera is always drawn");
    rest("camera turns slowly"); reused = 0; for (unsigned i = 0; i < 6000; ++i) { now_facts.turn[0] += 2e-7f; frame(); }
    if (reused < 3000) fail("a creeping camera is always drawn");
    rest("camera glides"); now_facts.camera_busy = 1; moving(700); now_facts.camera_busy = 0; run(3000);
    rest("selection, outline fades in"); input(); moving(1500); run(3000);
    rest("tool in the hand"); now_facts.tool = 1; moving(2500); now_facts.tool = 0; run(3000);
    rest("overlay, event, weather, another city: a state value"); now_facts.state[FP_CITY_FACTS - 2] = 1; ++version; frame(); run(3000);
    rest("settings: the last state value"); now_facts.state[FP_CITY_FACTS - 1] = 1; ++version; frame(); run(3000);
    rest("a change settles"); now_facts.state[3] = 1; moving(900); run(3000);
    rest("world map"); now_facts.map = 1; moving(3000); now_facts.map = 0; ++version; run(3000);
    rest("loading"); now_facts.loading = 1; moving(3000); now_facts.loading = 0; ++version; run(3000);
    rest("no city"); now_facts.city = 0; moving(3000); now_facts.city = 1; ++version; run(3000);
    rest("photo mode, save list"); now_facts.screen = 1; moving(3000); now_facts.screen = 0; run(3000);
    rest("switched off"); now_facts.on = 0; moving(3000); now_facts.on = 1; run(3000);
    rest("behind a covering screen"); now_facts.hidden = 1; for (unsigned i = 0; i < 200; ++i) { if (frame() == FP_CITY_REUSE) fail("reused behind a screen"); }
    now_facts.hidden = 0; ++version; if (frame() == FP_CITY_REUSE) fail("old picture after the screen"); run(3000);
    rest("the renderer lost its picture"); run(100); kept = 0; if (frame() == FP_CITY_REUSE) fail("reuse without a picture"); run(3000);
    rest("full-screen menu"); now_facts.menu = 1; now_facts.state[4] = 1; if (frame() == FP_CITY_REUSE) fail("no fresh picture for the menu"); run(3000);
    reused = 0; for (unsigned i = 0; i < 200; ++i) { input(); frame(); } if (reused != 200) fail("a touch in the menu draws the city");
    now_facts.menu = 0; now_facts.state[4] = 0; ++version; if (frame() == FP_CITY_REUSE) fail("old picture after the menu"); run(3000);
    rest("changes one after another");
    for (unsigned i = 0; i < 60; ++i) { ++now_facts.state[2]; ++version; frame(); run(i * 40); }
    rest("counter of the pictures wraps"); rule.number = UINT32_MAX; kept = UINT32_MAX; ++now_facts.state[2]; ++version; frame(); run(3000);
    if (!rule.number) fail("number 0 means no picture");
    printf("PASS %u frames\n", frames);
    return 0;
}
