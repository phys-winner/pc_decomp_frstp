"""Host policy execution and source contracts for Android-only modernization paths."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]


def read(name):
    return (ROOT / name).read_text(encoding='utf-8')


def method(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def test_core_policy_fixtures():
    build = ROOT / 'build'
    build.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='modernize-', dir=build) as temp:
        binary = (Path(temp).relative_to(ROOT) / 'core').as_posix()
        if os.name == 'nt' and shutil.which('zig'):
            executable = Path(temp) / 'core.exe'
            subprocess.run([shutil.which('zig'), 'cc', '-target', 'x86_64-windows-gnu', '-UNDEBUG',
                            '-std=c11', '-Wall', '-Wextra', '-Werror', '-I.',
                            'tests/modernize_core_fixture.c', '-o', str(executable)], cwd=ROOT,
                           check=True, capture_output=True, text=True, timeout=90)
            subprocess.run([str(executable)], cwd=ROOT, check=True, capture_output=True, text=True, timeout=90)
        else:
            prefix = []
            if os.name == 'nt':
                prefix = ['wsl.exe', '--cd', '/mnt/' + ROOT.drive[0].lower() + ROOT.as_posix()[2:], '--']
            subprocess.run(prefix + ['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-I.',
                           'tests/modernize_core_fixture.c', '-o', binary], cwd=ROOT, check=True)
            subprocess.run(prefix + [binary], cwd=ROOT, check=True)


def test_native_worker_entry_points():
    entries = {
        'android/host/frame_profile.c': 'watchdog',
        'android/host/heap_memory_capture.inc': 'memory-capture',
        'android/host/win64_window.c': 'event-pump',
        'android/vulkan/lib/device.cpp': 'vulkan-submit',
        'android/vulkan/lib/geometry.cpp': 'geometry',
        'android/vulkan/lib/pipeline.cpp': 'pipeline-cache',
        'android/texconv/texconv.cpp': 'astc-convert',
    }
    for path, name in entries.items():
        assert f'fp_native_worker("{name}",' in read(path)
    helper = read('android/host/native_worker.h')
    assert 'sched_setaffinity' in helper and 'sched_getaffinity' in helper
    assert 'CPU_EQUAL' in helper and 'setpriority(PRIO_PROCESS, 0, 10)' in helper
    assert 'FpNativeScope driver_workers' in read('android/vulkan/lib/device.cpp')
    audio = read('android/host/win64_openal.c')
    assert all(f'"{s}"' in audio for s in ('audio-device', 'audio-context', 'audio-reopen'))


def test_core_monitor_learning_clipping_and_rejected_pool():
    source = read('android/host/thread_placement.c')
    implementation = method(source, 'static long core_read(unsigned cpu, const char *leaf) {')
    source = source.replace(implementation, 'static long core_read(unsigned cpu, const char *leaf);')
    source = source.replace('fp_native_worker("core-monitor", 1);', '(void)0;')
    prefix = r'''
#define _GNU_SOURCE
#ifdef _WIN32
#include <stdlib.h>
static int fixture_setenv(const char *n,const char *v,int overwrite) {
    if(!overwrite&&getenv(n)) return 0;
    return _putenv_s(n,v);
}
#define setenv fixture_setenv
#endif
#include "android/host/native_worker.h"
#include <time.h>
#include <string.h>
#include <stdint.h>
#include <assert.h>
static unsigned iteration, observed, scenario, pool_pins;
static int fake_get(pid_t,size_t,cpu_set_t*);
static int fake_set(pid_t,size_t,const cpu_set_t*);
static int fake_time(clockid_t,struct timespec*);
static int fake_sleep(const struct timespec*,struct timespec*);
static int fake_access(const char*,int);
#define sched_getaffinity fake_get
#define sched_setaffinity fake_set
#define clock_gettime fake_time
#define nanosleep fake_sleep
#define access fake_access
'''
    suffix = r'''
static int fake_get(pid_t tid,size_t size,cpu_set_t *out) {
    (void)tid;(void)size;
    if(iteration>100){errno=ESRCH;return -1;}
    CPU_ZERO(out);for(unsigned i=0;i<8;i++)if(observed>>i&1)CPU_SET(i,out);
    return 0;
}
static int fake_set(pid_t tid,size_t size,const cpu_set_t *in) {
    (void)tid;(void)size;unsigned mask=0;
    for(unsigned i=0;i<8;i++)if(CPU_ISSET(i,in))mask|=1u<<i;
    if(mask==0xf0){++pool_pins;if(scenario==2){errno=EINVAL;return -1;}}
    observed=scenario==1&&mask==0x80?0x40:mask;return 0;
}
static int fake_time(clockid_t clock,struct timespec *t) {
    (void)clock;t->tv_sec=iteration/100;t->tv_nsec=(iteration%100)*10000000;return 0;
}
static int fake_sleep(const struct timespec *t,struct timespec *remain) {
    (void)t;(void)remain;++iteration;
    if(scenario==0&&atomic_load(&policy)==0)observed=0x70;
    return 0;
}
static int fake_access(const char *path,int mode) {
    (void)mode;unsigned cpu=64;
    return sscanf(path,"/sys/devices/system/cpu/cpu%u",&cpu)==1&&cpu<8?0:-1;
}
static long core_read(unsigned cpu,const char *leaf) {
    if(!strcmp(leaf,"online"))return 1;
    if(!strcmp(leaf,"cpu_capacity"))return cpu<4?400:cpu==7?1024:950;
    return cpu<4?2200000:cpu==7?3350000:3200000;
}
int main(void) {
    atomic_store(&main_thread,99);android_mask_valid=1;fight_enabled=1;
    CPU_ZERO(&android_mask);for(unsigned i=0;i<8;i++)CPU_SET(i,&android_mask);
    for(scenario=0;scenario<3;scenario++) {
        iteration=pool_pins=0;observed=0x80;pool_forced=scenario==2;atomic_store(&policy,0);
        core_monitor((void*)(uintptr_t)0x80);
        if(scenario==0){assert(atomic_load(&policy)==1);assert(pool_pins==1);}
        if(scenario==1){assert(atomic_load(&policy)==0);assert(pool_pins==0);}
        if(scenario==2){assert(atomic_load(&policy)==2);assert(observed==0xff);}
    }
}
'''
    build = ROOT / 'build'
    build.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='core-monitor-', dir=build) as temp:
        directory = Path(temp)
        fixture = directory / 'monitor.c'
        fixture.write_text(prefix + source + suffix, encoding='utf-8')
        relative = directory.relative_to(ROOT).as_posix()
        if os.name == 'nt' and shutil.which('zig'):
            shims = directory / 'shims'
            (shims / 'sys').mkdir(parents=True)
            (shims / 'sched.h').write_text(r'''#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define CPU_SETSIZE 1024
typedef struct { uint64_t bits[CPU_SETSIZE/64]; } cpu_set_t;
static inline void fixture_cpu_zero(cpu_set_t *s){memset(s,0,sizeof(*s));}
static inline void fixture_cpu_set(unsigned c,cpu_set_t *s){if(c<CPU_SETSIZE)s->bits[c/64]|=UINT64_C(1)<<(c%64);}
static inline int fixture_cpu_isset(unsigned c,const cpu_set_t *s){return c<CPU_SETSIZE&&(s->bits[c/64]>>(c%64)&1);}
static inline int fixture_cpu_count(const cpu_set_t *s){int n=0;for(unsigned i=0;i<CPU_SETSIZE;i++)n+=fixture_cpu_isset(i,s);return n;}
#define CPU_ZERO(s) fixture_cpu_zero(s)
#define CPU_SET(c,s) fixture_cpu_set((c),(s))
#define CPU_ISSET(c,s) fixture_cpu_isset((c),(s))
#define CPU_COUNT(s) fixture_cpu_count(s)
#define CPU_EQUAL(a,b) (memcmp((a),(b),sizeof(cpu_set_t))==0)
int sched_getaffinity(int,size_t,cpu_set_t*);
int sched_setaffinity(int,size_t,const cpu_set_t*);
''', encoding='utf-8')
            (shims / 'unistd.h').write_text(r'''#pragma once
typedef int pid_t;
#define F_OK 0
static inline int access(const char*,int){return -1;}
static inline pid_t getpid(void){return 1;}
static inline pid_t gettid(void){return 1;}
''', encoding='utf-8')
            (shims / 'sys/resource.h').write_text(r'''#pragma once
#define PRIO_PROCESS 0
static inline int setpriority(int,int,int){return 0;}
''', encoding='utf-8')
            (shims / 'pthread.h').write_text(r'''#pragma once
typedef unsigned long pthread_t;
static inline int pthread_create(pthread_t*,const void*,void*(*)(void*),void*){return 1;}
static inline int pthread_detach(pthread_t){return 0;}
''', encoding='utf-8')
            (shims / 'time.h').write_text(r'''#pragma once
typedef int clockid_t;
struct timespec { long tv_sec; long tv_nsec; };
#define CLOCK_MONOTONIC 1
''', encoding='utf-8')
            executable = directory / 'monitor.exe'
            subprocess.run([shutil.which('zig'), 'cc', '-target', 'x86_64-windows-gnu', '-std=c11',
                            '-O2', '-UNDEBUG', '-I' + str(shims), '-I.', '-Iandroid/host',
                            relative + '/monitor.c', '-o', str(executable)], cwd=ROOT,
                           check=True, capture_output=True, text=True, timeout=90)
            subprocess.run([str(executable)], cwd=ROOT, check=True, capture_output=True, text=True, timeout=90)
        else:
            command = []
            if os.name == 'nt':
                command = ['wsl.exe', '--cd', '/mnt/' + ROOT.drive[0].lower() + ROOT.as_posix()[2:], '--']
            subprocess.run(command + ['cc', '-std=c11', '-I.', '-Iandroid/host', relative + '/monitor.c',
                                      '-pthread', '-o', relative + '/monitor'], cwd=ROOT, check=True, capture_output=True)
            subprocess.run(command + [relative + '/monitor'], cwd=ROOT, check=True, capture_output=True)


def test_core_fight_launcher_and_monitor():
    option = next(o for o in json.loads(read('android/port.json'))['options'] if o['key'] == 'core_fight')
    assert option['default'] == 'off'
    assert option['defaultWhen'] == [{'os': 'hyperos', 'value': 'auto'}]
    assert {c['value'] for c in option['choices']} == {'off', 'auto', 'pool'}
    launch = read('android/launcher-base/android/src/port/launcher/Launch.java')
    assert 'HyperOs.detected()' in launch and 'PORT_OPTION_SOURCE_' in launch
    assert launch.index('if (saved != null) return saved;') < launch.index('String[] rule = defaultRule(option);')
    monitor = read('android/host/thread_placement.c')
    assert 'PORT_CORE_POOL_PAUSE_NS' in monitor and '10000000' in monitor
    assert 'port_core_fight_note(&fight, now)' in monitor and 'actual != accepted' in monitor
    assert 'android-fallback' in monitor and 'if (learned && now >= maintenance)' in monitor
    assert 'frostpunk_thread_placement_frame();' in read('android/vulkan/lib/present.cpp')


def test_swipe_filter_executes(tmp_path):
    body = method(read('android/app/CrashReport.java'), 'static boolean userRemovedTask(')
    body = body.replace('android.app.ApplicationExitInfo.REASON_OTHER', '13')
    fixture = '''import java.util.Locale;
class SwipeCheck {
BODY
public static void main(String[] args) {
  assert userRemovedTask(13,0,"SwipeUpClean");
  assert userRemovedTask(13,0,"[REMOVE TASK] remove-task");
  assert userRemovedTask(13,0,"remove-by-pid");
  assert !userRemovedTask(13,9,"SwipeUpClean");
  assert !userRemovedTask(5,0,"SwipeUpClean");
  assert !userRemovedTask(13,0,"low memory");
  assert !userRemovedTask(13,0,null);
}}
'''.replace('BODY', body)
    path = tmp_path / 'SwipeCheck.java'
    path.write_text(fixture, encoding='utf-8')
    subprocess.run(['javac', str(path)], check=True, capture_output=True)
    subprocess.run(['java', '-ea', '-cp', str(tmp_path), 'SwipeCheck'], check=True, capture_output=True)
    quiet = method(read('android/app/GameWatchActivity.java'), 'private boolean quiet(')
    assert quiet.index('if (nativeReason') < quiet.index('CrashReport.userRemovedTask')
    assert quiet.index('exitCode != 0') < quiet.index('CrashReport.userRemovedTask')


def test_real_pad_and_touch_option():
    source = read('android/app/TouchControls.java')
    guard = method(source, 'static boolean realGamepad(')
    assert all(s in guard for s in ('isVirtual()', 'fingerprint', 'uinput-fpc', 'uinput-goodix', 'gpio-keys', 'hasKeys', 'getMotionRange'))
    for name in ('boolean gamepadKey(', 'boolean gamepadMotion(', 'void gamepadAxes('):
        assert 'realGamepad(' in method(source, name)
    assert 'hideTouchForGamepad()' in method(source, 'private void updateCenterMode(')
    assert 'hideTouchForGamepad()' in method(source, 'protected void onDraw(')
    assert '"gamepad_touch"' in method(source, 'private boolean hideTouchForGamepad(')


def test_stylus_routes_before_fingers():
    source = read('android/app/TouchControls.java')
    touch = method(source, 'public boolean onTouchEvent(')
    assert touch.index('stylusEvent(event)') < touch.index('constructionTouch(event)')
    assert 'stylusEvent(event)' in method(source, 'public boolean onGenericMotionEvent(')
    pen = method(source, 'private boolean stylus(')
    assert all(s in pen for s in ('ACTION_DOWN', 'ACTION_UP', 'ACTION_CANCEL', 'ACTION_HOVER_EXIT', 'BUTTON_STYLUS_PRIMARY', 'BUTTON_SECONDARY', 'BUTTON_PRIMARY', 'nativeMouse('))
    assert 'TOOL_TYPE_STYLUS' in method(source, 'private static boolean stylusEvent(')


def test_rumble_import_bridge_and_off():
    host = read('android/host/win64.c')
    assert '"XInputSetState"' in host and 'frostpunk_android_rumble(left,right)' in host
    assert '"onNativeRumble","(II)Z"' in read('android/app/app.c')
    source = read('android/app/TouchControls.java')
    rumble = method(source, 'synchronized boolean rumble(')
    assert '"rumble"' in rumble and 'getVibratorManager()' in rumble
    assert 'getVibrator()' in rumble and 'VIBRATOR_SERVICE' in rumble
    assert 'createOneShot(800, amplitude)' in rumble
    assert 'stopRumble();' in method(source, 'void cancel()')
    assert 'android.permission.VIBRATE' in read('android/app/AndroidManifest.xml')


def test_game_mode_resource_and_packaging():
    node = ET.fromstring(read('android/app/res/xml/game_mode_config.xml'))
    android = '{http://schemas.android.com/apk/res/android}'
    assert node.tag == 'game-mode-config'
    assert node.attrib == {android + 'allowGameDownscaling': 'false', android + 'allowGameFpsOverride': 'false'}
    prepare = read('tools/android_launcher.py')
    assert 'android:name="android.game_mode_config" android:resource="@xml/game_mode_config"' in prepare
    assert "ROOT / 'android/app/res'" in read('tools/fastbuild.py')


def test_existing_background_pipeline_saves():
    present = read('android/vulkan/lib/present.cpp')
    assert 'next_pipeline_cache_frame += 900' in present
    assert 'g_ctx.pipelines_created != saved_pipeline_count && pipeline_cache_save_async("frame")' in present
    cache = read('android/vulkan/lib/pipeline.cpp')
    assert 'std::thread([why]' in cache and 'saved_cache_path + ".part"' in cache
    assert 'rename(part.c_str(), saved_cache_path.c_str())' in cache
    assert 'cache_device_lost' in cache
    # DXVK already drains a writer queue during play, rather than waiting for process exit.
    dxvk = read('reference/dxvk/src/dxvk/dxvk_state_cache.cpp')
    writer = method(dxvk, 'void DxvkStateCache::writerFunc()')
    assert 'm_writerQueue.pop()' in writer and 'writeCacheEntry(file, entry)' in writer
