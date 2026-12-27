"""A technology name is centred with the pivot it is drawn with, whenever the engine's queue thread sets that pivot."""
from pathlib import Path
import json
import subprocess

import pytest

from windows_host import zig_on_windows


@pytest.fixture(scope='module')
def run():
    root = Path(__file__).resolve().parents[1]
    zig = zig_on_windows()
    if not zig:
        pytest.skip('zig is needed for the host build')
    out = root / 'build/windows-host/tech-name-pivot'
    out.mkdir(parents=True, exist_ok=True)
    guest = (root / 'tests/mobile_controls_fixture.c').read_text(encoding='utf-8')
    assert guest.count('int main(int argc,char **argv){') == 1
    guest = guest.replace('int main(int argc,char **argv){', 'int fixture_main(int argc,char **argv){')
    guest = guest.replace('int clock_gettime(', 'int fixture_clock_gettime(').replace(
        '#include <stdlib.h>', '#include <stdlib.h>\nstatic int fixture_setenv(const char *n,const char *v,int o){'
        'if(!o&&getenv(n))return 0;return _putenv_s(n,v);}\n#define setenv fixture_setenv')
    (out / 'guest.c').write_text(guest, encoding='utf-8')
    (out / 'clock_redirect.h').write_text('#include <time.h>\nint fixture_clock_gettime(clockid_t, struct timespec *);\n'
                                          '#define clock_gettime fixture_clock_gettime\n', encoding='utf-8')
    host = root / 'android/host'
    common = [zig, 'cc', '-target', 'x86_64-windows-gnu', '-D_GNU_SOURCE', '-O2', '-UNDEBUG', '-pthread', '-w',
              '-I' + str(root / 'tests'), '-I' + str(root / 'native/runtime64'), '-I' + str(host),
              '-I' + str(root / 'reference/dxvk/include/vulkan/include')]
    subprocess.run(common + ['-c', str(out / 'guest.c'), '-o', str(out / 'guest.o')], cwd=root, check=True, timeout=120)

    def execute(production, name):
        subprocess.run(common + ['-include', str(out / 'clock_redirect.h'), f'-DTECH_NAME_PRODUCTION="{production.as_posix()}"', '-c',
                                 str(root / 'tests/tech_name_pivot_fixture.c'), '-o', str(out / (name + '.o'))], cwd=root, check=True, timeout=120)
        exe = out / (name + '.exe')
        subprocess.run([zig, 'cc', '-target', 'x86_64-windows-gnu', '-pthread', str(out / 'guest.o'), str(out / (name + '.o')), '-lm',
                        '-o', str(exe)], cwd=root, check=True, timeout=120)
        done = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120)
        assert done.returncode == 0, done.stderr[-2000:]
        return json.loads(done.stdout.strip().splitlines()[-1])

    execute.host, execute.out = host, out
    return execute


def test_every_moment_of_the_queue_gives_the_same_place(run):
    result = run(run.host / 'mobile_controls.c', 'production')
    assert result['checked'] == 72 and result['wrong'] == result['wrong_y'] == result['wrong_first'] == 0, result


def test_the_live_pivot_fails_the_same_check(run):
    """The switch value that turns the pivot rule off (debug.fp.fix_pin=15) brings the jump of 6 units * scale back."""
    source = (run.host / 'mobile_phone_law_fixes.inc').read_text(encoding='utf-8')
    assert source.count('value=63;') == 2
    old = run.out / 'old'
    old.mkdir(exist_ok=True)
    (old / 'mobile_phone_law_fixes.inc').write_text(source.replace('value=63;', 'value=15;'), encoding='utf-8')
    (old / 'mobile_controls.c').write_text((run.host / 'mobile_controls.c').read_text(encoding='utf-8'), encoding='utf-8')
    result = run(old / 'mobile_controls.c', 'live')
    assert result['wrong'] > 0 and abs(result['worst'] - 6 * .5333) < .01, result
    assert result['wrong_y'] > 0 and result['wrong_first'] > 0, result
