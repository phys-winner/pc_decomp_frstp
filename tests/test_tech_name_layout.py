"""Technology names are laid out once: a settled pass lays out no text, and every pass draws what the old way draws."""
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
    out = root / 'build/windows-host/tech-name-layout'
    out.mkdir(parents=True, exist_ok=True)
    guest = (root / 'tests/mobile_controls_fixture.c').read_text(encoding='utf-8')
    hook = 'void dispatch(CPU *c,uint64_t target){\n'
    assert guest.count('int main(int argc,char **argv){') == 1 and guest.count(hook) == 1
    guest = guest.replace('int main(int argc,char **argv){', 'int fixture_main(int argc,char **argv){')
    guest = guest.replace(hook, 'void fixture_name_size(uint64_t,const float*);void fixture_name_layout(uint64_t);void fixture_name_scale(void);\n'
                          'void fixture_set_scale(unsigned v){scale=v;}\n' + hook +
                          '    unsigned name_id=c->rcx>0x10000?rd32(c->rcx+0x1e4):0;if(name_id>=112200&&name_id<112300){\n'
                          '        if(target==UINT64_C(0x140ec4c70)){fixture_name_size(c->rcx,(const float*)(uintptr_t)c->rdx);c->rip=pop64(c);return;}\n'
                          '        if(target==UINT64_C(0x140ec46e0))fixture_name_scale();\n'
                          '        if(target==UINT64_C(0x140fb4090)){wr8(c->rcx+0x40e,0);fixture_name_layout(c->rcx);c->rip=pop64(c);return;}}\n')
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

    def execute(name, *changes):
        """Build the production source, with (file, old, new, count) replacements, and return its passes and its summary."""
        folder = out / name
        folder.mkdir(exist_ok=True)
        files = {'mobile_controls.c'} | {c[0] for c in changes}
        for file in files:
            text = (host / file).read_text(encoding='utf-8')
            for changed, old, new, count in changes:
                if changed == file:
                    assert text.count(old) == count, old
                    text = text.replace(old, new)
            (folder / file).write_text(text, encoding='utf-8')
        subprocess.run(common + ['-include', str(out / 'clock_redirect.h'), f'-DTECH_NAME_PRODUCTION="{(folder / "mobile_controls.c").as_posix()}"', '-c',
                                 str(root / 'tests/tech_name_layout_fixture.c'), '-o', str(folder / 'fixture.o')], cwd=root, check=True, timeout=120)
        exe = folder / 'fixture.exe'
        subprocess.run([zig, 'cc', '-target', 'x86_64-windows-gnu', '-pthread', str(out / 'guest.o'), str(folder / 'fixture.o'), '-lm',
                        '-o', str(exe)], cwd=root, check=True, timeout=120)
        done = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120)
        assert done.returncode == 0, done.stderr[-2000:]
        lines = done.stdout.strip().splitlines()
        return lines[:-1], json.loads(lines[-1])

    return execute


@pytest.fixture(scope='module')
def production(run):
    return run('production')


def test_a_settled_name_is_not_laid_out_again(production):
    result = production[1]
    assert result['settled'] > 500 and result['layouts'] == 0 and result['sizes'] == 0, result


def test_every_pass_draws_the_same_as_without_the_rule(run, production):
    """debug.fp.fix_pin=31 is the old way: both recipes lay every name out in every pass."""
    old, result = run('every-pass', ('mobile_phone_law_fixes.inc', 'value=63;', 'value=31;', 2))
    assert result['layouts'] > 2 * result['settled'], result
    assert len(old) == len(production[0]) > 10000
    different = [(a, b) for a, b in zip(old, production[0]) if a != b]
    assert not different, (len(different), different[:2])


def test_a_reviewed_box_is_placed_with_the_pivot_of_its_own_size(run, production):
    assert production[1]['review_box_wrong'] == 0, production[1]
    _, result = run('live-pivot', ('mobile_phone_readability.inc', 'if(fabsf(live+.5f*s->before[4+i])>.02f)pivot[i]=live;', 'pivot[i]=live;', 1))
    assert result['review_box_wrong'] == 1, result
