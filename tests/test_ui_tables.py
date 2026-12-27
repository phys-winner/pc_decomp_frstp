"""Widget tables and caches forget deleted widgets: a new one is enlarged after thousands of others, a living one keeps its authored size."""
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
    out = root / 'build/windows-host/ui-tables'
    out.mkdir(parents=True, exist_ok=True)
    guest = (root / 'tests/mobile_controls_fixture.c').read_text(encoding='utf-8')
    for old, new in (('int main(int argc,char **argv){', 'int fixture_main(int argc,char **argv){'),
                     ('static unsigned scale=150,', 'unsigned scale=150;static unsigned '),
                     ('static uint64_t test_milliseconds=', 'uint64_t test_milliseconds=')):
        assert guest.count(old) == 1
        guest = guest.replace(old, new)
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
    source = (host / 'mobile_controls.c').read_text(encoding='utf-8')

    def execute(name, old=None, new=None):
        production = host / 'mobile_controls.c'
        if old:
            assert source.count(old) == 1
            production = out / (name + '.c')
            production.write_text(source.replace(old, new), encoding='utf-8')
        subprocess.run(common + ['-include', str(out / 'clock_redirect.h'), f'-DUI_TABLES_PRODUCTION="{production.as_posix()}"', '-c',
                                 str(root / 'tests/ui_tables_fixture.c'), '-o', str(out / (name + '.o'))], cwd=root, check=True, timeout=120)
        exe = out / (name + '.exe')
        subprocess.run([zig, 'cc', '-target', 'x86_64-windows-gnu', '-pthread', str(out / 'guest.o'), str(out / (name + '.o')), '-lm',
                        '-o', str(exe)], cwd=root, check=True, timeout=120)
        done = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120)
        assert done.returncode == 0, done.stderr[-2000:]
        return json.loads(done.stdout.strip().splitlines()[-1])

    return execute


GONE = 'if(!handle||rd64(handle))return 0;'


def test_new_widgets_are_enlarged_after_thousands_of_deleted_ones(run):
    result = run('production')
    assert result['built'] > 3 * 4096 and result['font'] == result['living'] > 12, result
    assert result['small'] == result['wrong'] == result['refused'] == 0, result
    assert result['living_end'] == result['away_end'] == result['font'] and result['restored'] == [12, 12, 12], result
    assert result['most_percent'] < 60 and result['handles'] < 6000, result
    assert result['readable'] > 3 * 4096 and result['laws'] < 600, result
    # Two rows of the residents list and two comments, the second of each off the screen for a long time.
    assert min(result['pools_enlarged']) > 0 and result['pools_end'] == [0, 0, 0, 0], result


def test_without_forgetting_the_tables_fill_up(run):
    result = run('never', GONE, 'return 0;')
    assert result['small'] > 1000 and result['refused'] > 1000, result


def test_a_living_widget_that_is_forgotten_is_enlarged_from_its_enlarged_size(run):
    # Off the screen is not gone: with this rule the authored values of living widgets are lost.
    result = run('off_screen', GONE, 'if(!handle||(rd64(handle)&&rd64(rd64(handle)+0x230)))return 0;')
    assert result['wrong'] > 0 and result['pools_end'][0] == result['pools_end'][2] == 0 < result['pools_end'][3], result
