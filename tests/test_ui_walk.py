"""The restore walk that goes only down the noted ways gives back the same widgets as the walk over the whole tree."""
from pathlib import Path
import json
import subprocess

import pytest

from windows_host import zig_on_windows


def test_short_walk_matches_the_complete_one():
    root = Path(__file__).resolve().parents[1]
    zig = zig_on_windows()
    if not zig:
        pytest.skip('zig is needed for the host build')
    out = root / 'build/windows-host/ui-walk'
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
    common = [zig, 'cc', '-target', 'x86_64-windows-gnu', '-D_GNU_SOURCE', '-O2', '-UNDEBUG', '-pthread', '-w',
              '-I' + str(root / 'tests'), '-I' + str(root / 'native/runtime64'), '-I' + str(root / 'android/host'),
              '-I' + str(root / 'reference/dxvk/include/vulkan/include')]
    for source, name, extra in ((out / 'guest.c', 'guest.o', []),
                                (root / 'tests/ui_walk_fixture.c', 'walk.o', ['-include', str(out / 'clock_redirect.h')])):
        subprocess.run(common + extra + ['-c', str(source), '-o', str(out / name)], cwd=root, check=True, timeout=120)
    subprocess.run([zig, 'cc', '-target', 'x86_64-windows-gnu', '-pthread', str(out / 'guest.o'), str(out / 'walk.o'), '-lm',
                    '-o', str(out / 'ui_walk.exe')], cwd=root, check=True, timeout=120)
    run = subprocess.run([str(out / 'ui_walk.exe')], capture_output=True, text=True, timeout=120)
    assert run.returncode == 0, run.stderr[-2000:]
    result = json.loads(run.stdout.strip().splitlines()[-1])
    assert result['ui_walk'] and result['restored'] > 1000 and result['moved'] > 100
