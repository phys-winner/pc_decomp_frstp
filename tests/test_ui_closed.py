"""A panel closed with its animation is skipped by our walks and laid out again before its first drawn frame."""
from concurrent.futures import ThreadPoolExecutor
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
    out = root / 'build/windows-host/ui-closed'
    out.mkdir(parents=True, exist_ok=True)
    guest = (root / 'tests/mobile_controls_fixture.c').read_text(encoding='utf-8')
    for old, new in (('int main(int argc,char **argv){', 'int fixture_main(int argc,char **argv){'),
                     ('static unsigned scale=150,', 'unsigned scale=150;static unsigned ')):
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
    # ui_closed_late_fixture.c answers the setters itself and passes the other calls on.
    dispatch = 'void dispatch(CPU *c,uint64_t target){'
    assert guest.count(dispatch) == 1
    (out / 'guest_late.c').write_text(guest.replace(dispatch, 'void dispatch(CPU *c,uint64_t target);\nvoid base_dispatch(CPU *c,uint64_t target){'),
                                      encoding='utf-8')
    for name in ('guest', 'guest_late'):
        subprocess.run(common + ['-c', str(out / f'{name}.c'), '-o', str(out / f'{name}.o')], cwd=root, check=True, timeout=120)
    source = (host / 'mobile_controls.c').read_text(encoding='utf-8')

    def execute(name, old=None, new=None, late=None):
        production = host / 'mobile_controls.c'
        if old:
            assert source.count(old) == 1
            production = out / (name + '.c')
            production.write_text(source.replace(old, new), encoding='utf-8')
        subprocess.run(common + ['-include', str(out / 'clock_redirect.h'), f'-DUI_CLOSED_PRODUCTION="{production.as_posix()}"', '-c',
                                 *([] if late is None else late), str(root / f"tests/ui_closed_{'' if late is None else 'late_'}fixture.c"), '-o', str(out / (name + '.o'))], cwd=root, check=True, timeout=120)
        exe = out / (name + '.exe')
        subprocess.run([zig, 'cc', '-target', 'x86_64-windows-gnu', '-pthread', str(out / ('guest.o' if late is None else 'guest_late.o')), str(out / (name + '.o')), '-lm',
                        '-o', str(exe)], cwd=root, check=True, timeout=120)
        done = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120)
        assert done.returncode == 0, done.stderr[-2000:]
        return json.loads(done.stdout.strip().splitlines()[-1])

    return execute


CLOSED = 'unsigned closed=!(rd8(node+0x270)&1)&&(rd32(node+0x30)&2);'


def test_a_closed_panel_is_skipped_and_laid_out_when_it_opens(run):
    result = run('production')
    assert result['old_way_wrote'] > 50 and result['skipped'] == result['checked'], result
    assert result['opened'] == 1500 and result['closing'] > 1000 and result['changed'] > 1000, result
    assert result['first_wrong'] == result['later_wrong'] == 0, result


def test_without_the_guard_the_closed_panel_is_laid_out_in_every_pass(run):
    result = run('without', CLOSED, 'unsigned closed=0;')
    assert result['old_way_wrote'] > 50 and result['skipped'] == result['checked'] - result['old_way_wrote'], result


@pytest.mark.parametrize('name,rule', [
    ('only_the_queue', 'unsigned closed=rd32(node+0x30)&2;'),            # still set in the pass before the first drawn frame
    ('only_shown', 'unsigned closed=!(rd8(node+0x270)&1);'),            # clear during the whole closing animation
])
def test_one_half_of_the_rule_draws_a_wrong_frame(run, name, rule):
    result = run(name, CLOSED, rule)
    assert result['first_wrong' if name == 'only_the_queue' else 'later_wrong'] > 0, result


SETTLE = 'enum{UI_CLOSED_SETTLE=12};'


@pytest.mark.parametrize('options', [['-DLAG=0'], ['-DLAG=1'], ['-DLAG=2'], ['-DLAW', '-DLAG=0'], ['-DLAW', '-DLAG=1']])
def test_the_first_frame_is_right_when_the_setters_answer_late(run, options):
    result = run('late' + ''.join(options), late=options)
    assert result['opened'] == 500 and (result['skipped'] > 1000) == ('-DLAW' not in options), result
    assert result['first'] == result['second'] == result['later'] == result['closing'] == 0, result


def test_the_passes_after_closing_and_the_scale_are_needed(run):
    key = 'if(!closed||memcmp(&panel->key,&key,sizeof(key)))'
    with ThreadPoolExecutor() as pool:
        wrong = [pool.submit(run, *case).result for case in (
            ('settle_2', SETTLE, SETTLE.replace('12', '2'), []), ('settle_8', SETTLE, SETTLE.replace('12', '8'), ['-DLAG=2']),
            ('no_key', key, 'if(!closed)', []))]
        assert all(result()['first'] > 0 for result in wrong), [result() for result in wrong]


def test_the_law_book_is_not_skipped(run):
    """Its recipe runs while it is closed and would size the text for the font of the engine."""
    rule = 'if((panel&UI_ROW_BIT(1))&&ui_panel_closed(node))return;'
    result = run('law_skipped', rule, 'if((panel&(UI_ROW_BIT(1)|UI_ROW_BIT(6)))&&ui_panel_closed(node))return;', late=['-DLAW'])
    assert result['first'] > 0, result
