"""Host-only developer-menu checks. Never builds build/fast or calls ADB."""
import json
from pathlib import Path
import shutil
import subprocess
import sys

from generate_debug_commands import generated, translations
from test_android_touch_controls import extract

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/relay-1128/m2-check'


def run(command, log):
    result = subprocess.run(list(map(str, command)), capture_output=True, text=True, encoding='utf-8', timeout=120)
    (OUT / log).write_text(result.stdout + result.stderr, encoding='utf-8')
    if result.returncode:
        raise RuntimeError(result.stdout + result.stderr)
    return result.stdout.strip()


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    _, words = translations()
    assert (ROOT / 'android/host/debug_commands_data.inc').read_text(encoding='utf-8') == generated()
    languages = set(json.loads((ROOT / 'android/port-settings-localization.json').read_text(encoding='utf-8')))
    assert len(languages) == 15 and all(set(value) == languages for value in words.values())
    source = (ROOT / 'android/app/TouchControls.java').read_text(encoding='utf-8')
    fixture = (ROOT / 'tests/TouchControlsCheck.java').read_text(encoding='utf-8')
    methods = ''.join(extract(source, signature) for signature in (
        'void presented()', 'private void showSpeedHint()', 'private void speedHintKnown()',
        'private float centerX()', 'private float centerY()', 'private void parkPointer()',
        'private void smoothZoom(', 'private void mapHint()', 'private void camera(', 'private void zoomWheel(',
        'private void releasePointer()', 'private void click(int button)', 'private void click(int button,boolean freeze)',
        'void pulse(', 'void cancel()', 'private void timeStart(', 'private void timeMove(',
        'private void timeEnd()', 'private final class Gesture'))
    methods = methods.replace('android.os.SystemClock.uptimeMillis()', 'TouchControls.now').replace('android.widget.Toast', 'Toast').replace('android.util.Log', 'Log')
    java_source = OUT / 'gesture/TouchControls.java'
    java_source.parent.mkdir(exist_ok=True)
    java_source.write_text(fixture.replace('/* PRODUCTION_METHODS */', methods), encoding='utf-8')
    compiler = shutil.which('javac')
    if not compiler:
        raise RuntimeError('javac required')
    run([compiler, '-encoding', 'UTF-8', '-d', java_source.parent, java_source], 'gesture-javac.log')
    java = Path(compiler).with_name('java.exe' if sys.platform == 'win32' else 'java')
    print(run([java, '-ea', '-cp', java_source.parent, 'TouchControls'], 'gesture.log'))
    hint_poll = extract((ROOT / 'android/app/DebugCommands.java').read_text(encoding='utf-8'), 'void poll()')
    hint_source = OUT / 'gesture/HintCheck.java'
    hint_source.write_text(r'''import java.util.*;
class HintCheck {
 static int state=3,logs;static String logged;static long loggedEpoch;long epoch=42;int lastState;boolean hintPending;
 final Activity activity=new Activity();final Preferences preferences=new Preferences();
 final HashMap<String,String> words=new HashMap<>();final ArrayList<Integer> entries=new ArrayList<>();
 static class Activity {boolean focus=true;boolean hasWindowFocus(){return focus;}boolean isFinishing(){return false;}boolean isDestroyed(){return false;}}
 static class Preferences {boolean shown;boolean getBoolean(String k,boolean f){return shown;}Preferences edit(){return this;}Preferences putBoolean(String k,boolean v){shown=v;return this;}void apply(){}}
 static class Toast {static final int LENGTH_LONG=1;static Toast last;static int count;Callback callback;
  static class Callback {public void onToastShown(){}public void onToastHidden(){}}
  static Toast makeText(Activity a,String t,int d){last=new Toast();return last;}void addCallback(Callback c){callback=c;}void show(){++count;}}
 static int nativeState(){return state;}boolean active(){return false;}void close(){}boolean read(){entries.add(1);return true;}
 String word(String key){return words.get(key);}static void nativeHintShown(String text,long e){++logs;logged=text;loggedEpoch=e;}
''' + hint_poll + r'''
 public static void main(String[] args){HintCheck t=new HintCheck();String ru="Удерживайте кнопку меню, чтобы открыть меню разработчика.";t.words.put("Hint",ru);
  state=1;t.poll();assert Toast.count==0;state=3;t.activity.focus=false;t.poll();assert Toast.count==0;
  t.activity.focus=true;t.poll();assert Toast.count==1&&logs==0&&!t.preferences.shown;
  t.poll();assert Toast.count==1;Toast.last.callback.onToastShown();assert t.preferences.shown&&logs==1&&logged.equals(ru)&&loggedEpoch==42;
  Toast.last.callback.onToastHidden();t.poll();assert Toast.count==1;
  System.out.println("hint fixture: PASS (ready/focus gates, pending suppression, actual shown callback, persisted once, Russian log payload)");}
}
''', encoding='utf-8')
    run([compiler, '-encoding', 'UTF-8', '-d', java_source.parent, hint_source], 'hint-javac.log')
    print(run([java, '-ea', '-cp', java_source.parent, 'HintCheck'], 'hint.log'))
    include = OUT / 'include/sys'
    include.mkdir(parents=True, exist_ok=True)
    (include / 'system_properties.h').write_text('#pragma once\n#define PROP_VALUE_MAX 92\nint __system_property_get(const char*,char*);\n')
    target = 'build/relay-1128/m2-check/debug-commands-fixture.exe'
    if sys.platform == 'win32' and shutil.which('zig'):
        common = ['zig', 'cc', '-target', 'x86_64-windows-gnu', '-D__ANDROID__', '-UNDEBUG', '-std=c11', '-O1',
                  '-Ibuild/relay-1128/m2-check/include', '-Ireference/dxvk/include/vulkan/include',
                  '-Iandroid/host', '-Inative/runtime64']
        redirect = OUT / 'clock-redirect.h'
        redirect.write_text('#include <time.h>\nint fixture_clock_gettime(clockid_t, struct timespec *);\n#define clock_gettime fixture_clock_gettime\n', encoding='utf-8')
        run([*common, '-c', 'tests/debug_commands_fixture.c', '-o', 'build/relay-1128/m2-check/debug-fixture.o'], 'native-fixture-compile.log')
        run([*common, '-include', redirect, '-c', 'android/host/debug_commands.c',
             '-o', 'build/relay-1128/m2-check/debug-commands.o'], 'native-production-compile.log')
        run(['zig', 'cc', '-target', 'x86_64-windows-gnu', 'build/relay-1128/m2-check/debug-fixture.o',
             'build/relay-1128/m2-check/debug-commands.o', '-pthread', '-lm', '-o', target], 'native-link.log')
        command = [str(ROOT / target)]
    else:
        prefix = ['wsl', '--cd', str(ROOT), '--exec'] if sys.platform == 'win32' else []
        target = target.removesuffix('.exe')
        run([*prefix, 'cc', '-D__ANDROID__', '-std=c11', '-O1',
             '-Ibuild/relay-1128/m2-check/include', '-Iandroid/host', '-Inative/runtime64',
             'tests/debug_commands_fixture.c', 'android/host/debug_commands.c', '-pthread', '-lm', '-o', target], 'native-compile.log')
        command = [*prefix, './' + target]
    print(run(command, 'native.log'))
    print(json.dumps(dict(success=True, flags=24, fixture_catalogue=33, stress_catalogue=615, stress_messages=583, localized_keys=len(words), languages=len(languages), device_actions=False)))


if __name__ == '__main__':
    main()
