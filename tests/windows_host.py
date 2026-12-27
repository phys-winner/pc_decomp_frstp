"""Host builds of the C fixtures with zig on Windows; None elsewhere, the caller then uses cc.

A copy of the real production source is compiled, never a rewritten one: only the clock is redirected to the fixture's,
and the property debug.fp.dilemma, which production reads on Android alone, comes from the environment.  A fixture that
ends with an error fails the caller, like check=True on the cc route.
"""
from pathlib import Path
import os
import shutil
import subprocess


def zig_on_windows():
    return shutil.which('zig') if os.name == 'nt' else None


def mobile_ui_fix_fixture(root, android):
    zig = zig_on_windows()
    if not zig:
        return None
    root = Path(root).resolve()
    out = root / 'build/windows-host/mobile-ui-fix'
    out.mkdir(parents=True, exist_ok=True)
    source = (root / 'tests/mobile_ui_fix_fixture.c').read_text(encoding='utf-8')
    if not android:
        source = source.replace(
            '#include <stdlib.h>',
            '#include <stdlib.h>\n#ifdef _WIN32\n'
            'static int fixture_setenv(const char *n,const char *v,int o){'
            'if(!o&&getenv(n))return 0;return _putenv_s(n,v);}\n'
            'static int fixture_unsetenv(const char *n){return _putenv_s(n,"");}\n'
            '#define setenv fixture_setenv\n#define unsetenv fixture_unsetenv\n#endif')
    fixture = out / 'mobile_ui_fix_fixture.c'
    fixture.write_text(source, encoding='utf-8')
    exe = out / ('android.exe' if android else 'host.exe')
    command = [zig, 'cc', '-target', 'x86_64-windows-gnu', '-D_GNU_SOURCE', '-UNDEBUG',
               '-Wall', '-Wextra', '-Werror', '-I' + str(root / 'tests')]
    if android:
        command.append('-D__ANDROID__')
    subprocess.run(command + [str(fixture), '-o', str(exe)], cwd=root,
                   check=True, capture_output=True, text=True, timeout=90)
    return subprocess.run([str(exe)], cwd=root, check=True, capture_output=True, text=True, timeout=90)


def mobile_controls_fixture(root, source_name, output_name, *arguments, fixture_properties=None, wrong=None):
    """Compile a mobile_controls fixture and the production TU with Zig's Windows target.

    wrong=(before, after) changes the production text for a variant that the fixture must reject."""
    zig = zig_on_windows()
    if not zig:
        return None
    root = Path(root).resolve()
    out = root / 'build/windows-host' / output_name
    out.mkdir(parents=True, exist_ok=True)
    fixture = (root / 'tests/mobile_controls_fixture.c').read_text(encoding='utf-8')
    fixture = fixture.replace('int clock_gettime(', 'int fixture_clock_gettime(')
    fixture = fixture.replace(
        '#include <stdlib.h>',
        '#include <stdlib.h>\n#ifdef _WIN32\n'
        'static int fixture_setenv(const char *n,const char *v,int overwrite){'
        'if(!overwrite&&getenv(n))return 0;return _putenv_s(n,v);}\n'
        '#define setenv fixture_setenv\n#endif')
    (out / 'mobile_controls_fixture.c').write_text(fixture, encoding='utf-8')
    (out / 'clock_redirect.h').write_text(
        '#include <time.h>\nint fixture_clock_gettime(clockid_t, struct timespec *);\n'
        '#define clock_gettime fixture_clock_gettime\n', encoding='utf-8')
    fixture_path = out / Path(source_name).name
    if source_name != 'tests/mobile_controls_fixture.c':
        fixture_path.write_text((root / source_name).read_text(encoding='utf-8'), encoding='utf-8')
    else:
        fixture_path = out / 'mobile_controls_fixture.c'
    readability_source = (root / 'android/host/mobile_phone_readability.inc').read_text(encoding='utf-8')
    property_anchor = ('        if(__system_property_get("debug.fp.dilemma_ink",text)>0&&sscanf(text,"%f,%f,%f",v,v+1,v+2)==3\n'
                       '           &&v[2]>0&&v[2]<4)memcpy(dilemma_ink,v,sizeof(dilemma_ink));\n#endif')
    property_host = ('        if(__system_property_get("debug.fp.dilemma_ink",text)>0&&sscanf(text,"%f,%f,%f",v,v+1,v+2)==3\n'
                     '           &&v[2]>0&&v[2]<4)memcpy(dilemma_ink,v,sizeof(dilemma_ink));\n'
                     '#else\n        const char *dilemma_override=getenv("debug.fp.dilemma");\n'
                     '        if(dilemma_override&&*dilemma_override)value=(unsigned)strtoul(dilemma_override,NULL,16);\n#endif')
    if readability_source.count(property_anchor) != 1:
        raise ValueError('Expected dilemma property block changed in mobile_phone_readability.inc')
    readability_source = readability_source.replace(property_anchor, property_host, 1)
    (out / 'mobile_phone_readability.inc').write_text(readability_source, encoding='utf-8')
    production_path = out / 'mobile_controls.c'
    production = (root / 'android/host/mobile_controls.c').read_text(encoding='utf-8')
    if wrong:
        assert production.count(wrong[0]) == 1, wrong[0]
        production = production.replace(*wrong)
    production_path.write_text(production, encoding='utf-8')
    common = [zig, 'cc', '-target', 'x86_64-windows-gnu', '-D_GNU_SOURCE', '-O2', '-UNDEBUG', '-pthread',
              '-I' + str(out), '-I' + str(root / 'tests'), '-I' + str(root / 'native/runtime64'),
              '-I' + str(root / 'android/host'), '-I' + str(root / 'reference/dxvk/include/vulkan/include')]
    fixture_obj, production_obj = out / 'fixture.o', out / 'mobile_controls.o'
    exe = out / (output_name + '.exe')
    subprocess.run(common + ['-c', str(fixture_path), '-o', str(fixture_obj)], cwd=root,
                   check=True, capture_output=True, text=True, timeout=90)
    subprocess.run(common + ['-include', str(out / 'clock_redirect.h'), '-c',
                             str(production_path), '-o', str(production_obj)], cwd=root,
                   check=True, capture_output=True, text=True, timeout=90)
    subprocess.run([zig, 'cc', '-target', 'x86_64-windows-gnu', '-pthread', str(fixture_obj),
                    str(production_obj), '-lm', '-o', str(exe)], cwd=root,
                   check=True, capture_output=True, text=True, timeout=90)
    env = os.environ.copy()
    if fixture_properties:
        env.update(fixture_properties)
    result = subprocess.run([str(exe), *arguments], cwd=root, env=env, capture_output=True, text=True, timeout=90)
    if wrong:
        assert result.returncode and 'Assertion failed' in result.stderr, 'the wrong variant passes: %s' % (wrong,)
        return None
    assert result.returncode == 0, '%s ended with %d\n%s' % (source_name, result.returncode, result.stderr[-2000:])
    return result
