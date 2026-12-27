"""Frame pacer: an untouched still picture drops to the idle rate, input restores the limit at once."""
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from leaf_probe import windows_toolchain  # noqa: E402

FIXTURE = r'''
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "frame_idle.h"
#define _Atomic
#define __attribute__(x)
#define memory_order_relaxed 0
#define atomic_load_explicit(p,o) (*(p))
#define atomic_store_explicit(p,v,o) (*(p)=(v))
#define CLOCK_MONOTONIC 1
#define TIMER_ABSTIME 1
#define MS UINT64_C(1000000)
#undef EINTR
#define EINTR 4
static uint64_t virtual_ns=UINT64_C(5000000000),touch_at;static unsigned still,sleeps;static uint32_t limit=60;
DEFAULTS
static void fp_port_debug_apply(void){}
static unsigned fp_mobile_picture_still(void){return still;}
static uint32_t frostpunk_android_frame_limit(void){return limit;}
void fp_frame_activity(void);
static int clock_gettime(int clock,struct timespec *t){(void)clock;t->tv_sec=(time_t)(virtual_ns/1000000000u);t->tv_nsec=(long)(virtual_ns%1000000000u);return 0;}
static int clock_nanosleep(int clock,int flags,const struct timespec *t,void *rest){
    uint64_t until=(uint64_t)t->tv_sec*1000000000u+(uint64_t)t->tv_nsec;(void)clock;(void)flags;(void)rest;
    assert(until>virtual_ns);++sleeps;
    if(touch_at&&touch_at>virtual_ns&&touch_at<=until){virtual_ns=touch_at;touch_at=0;fp_frame_activity();} /* another thread */
    virtual_ns=until;return 0;
}
SOURCE
/* Frames presented in `seconds` when each one takes `work` ns to produce. */
static unsigned run(unsigned seconds,uint64_t work){
    uint64_t end=virtual_ns+seconds*UINT64_C(1000000000);unsigned frames=0;
    while(virtual_ns<end){virtual_ns+=work;frostpunk_android_frame_pace();++frames;}
    return frames;
}
static void near(unsigned value,unsigned expected,int line){if(value+1<expected||value>expected+1){printf("line %d: %u, expected %u\n",line,value,expected);exit(1);}}
#define NEAR(value,expected) near(value,expected,__LINE__)
int main(void){
    static const unsigned limits[][2]={{15,15},{20,20},{24,24},{29,29},{30,30},{31,30},{40,30},{45,30},{47,30},{59,30},{60,30},{72,36},{75,38},{90,30},{120,30},{144,36},{165,33}};
    uint64_t now=virtual_ns;
    /* A new profile has row 35 off: a still picture keeps every limit. */
    for(unsigned i=0;i<sizeof(limits)/sizeof(limits[0]);++i){
        limit=limits[i][0];still=1;run(4,2*MS);NEAR(run(4,2*MS),4*limit);assert(frostpunk_android_frame_target()==limit);
    }
    pause_low_fps=1;run(4,2*MS);
    for(unsigned i=0;i<sizeof(limits)/sizeof(limits[0]);++i){
        limit=limits[i][0];still=0;NEAR(run(4,2*MS),4*limit);assert(frostpunk_android_frame_target()==limit); /* moving: never reduced */
        still=1;NEAR(run(2,2*MS),2*limit);                         /* the first seconds of a still picture */
        run(2,2*MS);unsigned idle=run(4,2*MS);near(idle,4*limits[i][1]-(limit==75?2:0),__LINE__);
        NEAR(frostpunk_android_frame_target(),limits[i][1]);assert(limit<30||idle>=4*30-1);
        /* A touch in the middle of a wait ends it at the next interval, and the full rate holds after it. */
        uint64_t interval=UINT64_C(1000000000)/limit;now=virtual_ns;touch_at=now+3*MS;frostpunk_android_frame_pace();
        assert(virtual_ns-now<=interval+3*MS);NEAR(run(2,2*MS),2*limit);assert(frostpunk_android_frame_target()==limit);
        /* The clock starts by itself (an event): the frame after the next check is a full-rate one. */
        run(4,2*MS);still=0;now=virtual_ns;frostpunk_android_frame_pace();assert(virtual_ns-now<=interval+MS);
    }
    limit=120;still=1;run(4,2*MS);NEAR(run(4,20*MS),120);          /* slower than the limit, faster than the idle rate */
    NEAR(run(4,50*MS),80);                                         /* slower than the idle rate: no waiting at all */
    fp_frame_idle_off=1;NEAR(run(4,2*MS),4*120);fp_frame_idle_off=0; /* the measurement switch */
    run(4,2*MS);NEAR(run(4,2*MS),120);pause_low_fps=0;now=virtual_ns;frostpunk_android_frame_pace(); /* row 35 off: at once, as without an idle rate */
    assert(virtual_ns-now<=UINT64_C(1000000000)/120+MS&&frostpunk_android_frame_target()==120);NEAR(run(4,2*MS),4*120);
    pause_low_fps=1;run(4,2*MS);NEAR(run(4,2*MS),120);
    limit=40;NEAR(run(4,28*MS),120);                               /* slower than the limit, faster than the idle rate */
    assert(fp_frame_interval_ns(120,10,20)==fp_rate_interval_ns(120));                         /* activity stamped after the clock was read */
    printf("FRAME_IDLE limits=%u PASS\n",(unsigned)(sizeof(limits)/sizeof(limits[0])));return 0;
}
'''


# The flag itself, from the interface snapshot to the pacer: production lines of mobile_controls.c.
FLAG = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "frame_idle.h"
#define _Atomic
#define memory_order_relaxed 0
#define atomic_load_explicit(p,o) (*(p))
#define atomic_store_explicit(p,v,o) (*(p)=(v))
#define atomic_store(p,v) (*(p)=(v))
static uint64_t virtual_ns=UINT64_C(5000000000);
static uint64_t monotonic_ns(void){return virtual_ns;}
STATE
static void snapshot(unsigned still){
STORE
}
int main(void){
    const uint64_t ms=UINT64_C(1000000);
    assert(!fp_mobile_picture_still());                                    /* no snapshot yet */
    for(unsigned i=0;i<200;++i){snapshot(1);virtual_ns+=100*ms;assert(fp_mobile_picture_still());} /* the oldest regular one */
    virtual_ns+=5000*ms;assert(!fp_mobile_picture_still());                /* the interface passes stopped: menu or pause seen last */
    snapshot(1);assert(fp_mobile_picture_still());snapshot(0);assert(!fp_mobile_picture_still());
    snapshot(1);RESET assert(!fp_mobile_picture_still());                  /* another picture */
    puts("FRAME_IDLE_FLAG PASS");return 0;
}
"""


def compile_and_run(name, source, fails=False):
    out = ROOT / 'build/frame-idle-test'
    out.mkdir(parents=True, exist_ok=True)
    unit, binary = out / (name + '.c'), out / (name + '.exe')
    unit.write_text(source, encoding='utf-8')
    bins, env = windows_toolchain()
    built = subprocess.run([str(bins / 'cl.exe'), '/nologo', '/W3', '/std:c11', '/I' + str(ROOT / 'android/host'), str(unit),
                            '/Fo' + str(out / (name + '.obj')), '/Fe' + str(binary)], env=env, capture_output=True, text=True, timeout=60)
    assert not built.returncode, built.stdout + built.stderr
    checked = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30, env=env)
    if fails:
        assert checked.returncode, name + ': the wrong variant passes'
        return
    assert not checked.returncode, checked.stdout + checked.stderr
    print(checked.stdout.strip())


def test_still_flag_expires():
    text = (ROOT / 'android/host/mobile_controls.c').read_text(encoding='utf-8')
    state = re.search(r'^static _Atomic \w+ picture_still\w*;.*$', text, re.M)[0]
    reader = re.search(r'^unsigned fp_mobile_picture_still\(void\)\{.*\}$', text, re.M)[0]
    store = re.search(r'^ *atomic_store_explicit\(&picture_still\w*,.*;$', text, re.M)[0]
    reset = re.search(r'city_still=0;(?:\w+=0;)*(atomic_store\(&picture_still\w*,0\);)', text)[1]
    compile_and_run('flag', FLAG.replace('STATE', state + '\n' + reader).replace('STORE', store).replace('RESET', reset))


def test_frame_idle():
    text = (ROOT / 'android/host/port_settings.c').read_text(encoding='utf-8')
    start = text.index('static _Atomic uint64_t frame_activity_ns;')
    end = text.index('\n}\n', text.index('void frostpunk_android_frame_pace(void){')) + 3
    source = text[start:end].replace('_Thread_local', '__declspec(thread)')
    defaults = '\n'.join(re.findall(r'^static _Atomic uint32_t pause_\w+(?: = \d)?;$', text, re.M))
    assert defaults.count('\n') == 1 and 'pause_low_fps;' in defaults, defaults
    fixture = FIXTURE.replace('DEFAULTS', defaults)
    compile_and_run('fixture', fixture.replace('SOURCE', source))
    compile_and_run('default', fixture.replace('SOURCE', source).replace('pause_low_fps;', 'pause_low_fps = 1;', 1), fails=True)
    allowed = 'return atomic_load_explicit(&pause_low_fps,memory_order_relaxed)&&!'
    assert source.count(allowed) == 1
    compile_and_run('row', fixture.replace('SOURCE', source.replace(allowed, 'return !')), fails=True)  # row 35 without effect


def test_still_pictures():
    """Which pictures count as still, with the production snapshot of the interface and the production camera pass."""
    sys.path.insert(0, str(ROOT / 'tests'))
    from windows_host import mobile_controls_fixture, zig_on_windows
    if not zig_on_windows():
        return
    variants = {'still': None,
                'still-no-pages': ('main_menu_page_visible=ui_shown_chain(control);', 'main_menu_page_visible=0;'),
                'still-expansions': ('"CUSTOM_SCENARIO"}', '"CUSTOM_SCENARIO","EXPANSIONS"}'),
                'still-cinematic': ('!loading&&!moving_screen_visible&&', '!loading&&'),
                'still-clock-runs': ('time_state_valid&&!current_speed&&', 'time_state_valid&&'),
                'still-camera-moves': ('&&!memcmp(rest,camera,sizeof(rest));', ';')}
    with ThreadPoolExecutor(len(variants)) as pool:
        results = {name: pool.submit(mobile_controls_fixture, ROOT, 'tests/mobile_controls_fixture.c', name, '--still', wrong=wrong)
                   for name, wrong in variants.items()}
        results = {name: result.result() for name, result in results.items()}
    assert '"still_pictures":true' in results['still'].stdout
    print('FRAME_IDLE still pictures PASS, 5 wrong variants rejected')


def test_timer_is_not_a_touch():
    """The overlay's 200 ms timer must not count as activity: it held the menu at the full rate (Pixel 10a, 2026-12-26)."""
    java = (ROOT / 'android/app/TouchControls.java').read_text(encoding='utf-8')
    poll = java[java.index('Runnable loadingPoll='):]
    poll = poll[:poll.index('}};')]
    assert 'nativeContextPoll(' in poll and 'nativeContext(' not in poll and re.search(r'[^.\w]mode\(', poll.replace('Not mode()', '')) is None, poll
    native = (ROOT / 'android/host/mobile_controls.c').read_text(encoding='utf-8')
    for name, touch in (('frostpunk_mobile_context(', True), ('frostpunk_mobile_context_poll(', False), ('static unsigned context_at(float x,float y) {', False)):
        at = native.index(name)
        body = native[at:native.index('\n}\n', at)]
        assert ('touch_activity()' in body) == touch, name
    print('FRAME_IDLE timer PASS')


if __name__ == '__main__':
    test_still_flag_expires()
    test_frame_idle()
    test_still_pictures()
    test_timer_is_not_a_touch()
