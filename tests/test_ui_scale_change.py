"""After a change of the interface scale every widget is as in a process that never had another one, whenever the engine's
queue thread executes the commands of the pass before."""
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
    out = root / 'build/windows-host/ui-scale-change'
    out.mkdir(parents=True, exist_ok=True)
    guest = (root / 'tests/mobile_controls_fixture.c').read_text(encoding='utf-8')
    for old, new in (('int main(int argc,char **argv){', 'int fixture_main(int argc,char **argv){'),
                     ('static unsigned scale=150,', 'unsigned scale=150;static unsigned '),
                     ('static uint64_t test_milliseconds=', 'uint64_t test_milliseconds='),
                     ('void dispatch(CPU *c,uint64_t target){\n',
                      'int fixture_queue(CPU*,uint64_t);\nvoid dispatch(CPU *c,uint64_t target){\n'
                      '    if(fixture_queue(c,target)){c->rip=pop64(c);return;}\n')):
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

    def execute(name, *changes):
        """Build the production source, with (file, old, new) replacements."""
        folder = out / name
        folder.mkdir(exist_ok=True)
        for file in ['mobile_controls.c', *(p.name for p in host.glob('mobile_*.inc'))]: # an include is looked up next to its includer
            source = (host / file).read_text(encoding='utf-8')
            for changed, old, new in changes:
                if changed == file:
                    assert source.count(old) == 1, old
                    source = source.replace(old, new)
            (folder / file).write_text(source, encoding='utf-8')
        subprocess.run(common + ['-include', str(out / 'clock_redirect.h'), f'-DUI_SCALE_PRODUCTION="{(folder / "mobile_controls.c").as_posix()}"', '-c',
                                 str(root / 'tests/ui_scale_change_fixture.c'), '-o', str(folder / 'fixture.o')], cwd=root, check=True, timeout=120)
        exe = folder / 'fixture.exe'
        subprocess.run([zig, 'cc', '-target', 'x86_64-windows-gnu', '-pthread', str(out / 'guest.o'), str(folder / 'fixture.o'), '-lm',
                        '-o', str(exe)], cwd=root, check=True, timeout=120)
        result = {'looks': [0] * 3, 'wrong': [0] * 3, 'first': [], 'thrown': 0}
        # One order of the two threads can miss a fault that another one shows.
        runs = [subprocess.Popen([str(exe), str(seed), *mode], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
                for seed in range(1, 9) for mode in ((), ('same',))]
        for done in runs:
            printed = done.communicate(timeout=120)[0]
            assert done.returncode == 0, printed[-2000:]
            one = json.loads(printed.strip().splitlines()[-1])
            result.update({key: one[key] for key in ('residents', 'lost', 'enlarged')})
            result['thrown'] += one['thrown']
            result['first'] += [message for message in one['first'] if message]
            for key in ('looks', 'wrong'):
                result[key] = [a + b for a, b in zip(result[key], one[key])]
        return result

    return execute


READABILITY = 'mobile_phone_readability.inc'


def test_every_scale_looks_like_a_fresh_process(run):
    result = run('production')
    assert min(result['looks']) > 1500 and result['enlarged'] > 20, result
    assert result['wrong'] == [0, 0, 0], result
    assert result['residents'] == 1 and result['lost'] == result['thrown'] == 0, result


def test_a_value_of_ours_taken_for_an_authored_one_stays(run):
    result = run('replayed', (READABILITY, 'if(!phone_review_replayed(s,pair,x,y))', 'if(1)'))
    assert result['wrong'][0] > 0, result


def test_a_setter_that_looks_only_at_the_live_value_leaves_ours_in_the_queue(run):
    result = run('live', (READABILITY, 'return s->sents[pair]&&!phone_review_same(s->sent[pair][0],x,y);', 'return 0;'))
    assert result['wrong'][0] > 0, result


def test_anchors_given_while_the_root_still_changes_its_size_move_the_event_panel(run):
    result = run('anchors', ('mobile_controls.c', '&&!small_event_child(node)', ''))
    assert result['wrong'][0] > 0, result


def test_the_rows_and_sizes_of_the_list_of_residents_are_given_back(run):
    result = run('residents', ('mobile_phone_ui200_a.inc', 'if(!enabled&&s->enlarged)phone_b_table_restore', 'if(0)phone_b_table_restore'))
    assert result['residents'] == 0, result
    result = run('flow', ('mobile_phone_panels.inc', 'if(applied_scale>100)phone_flows[i].enlarged=1;', 'phone_flows[i].enlarged=applied_scale>100;'))
    assert result['residents'] == 0, result


def test_the_engines_own_move_of_the_tab_row_is_kept(run):
    result = run('moved', (READABILITY, 'atomic_store(&s->moved,~moved);', ''))
    assert result['wrong'][0] > 0, result


def test_the_engines_move_between_giving_back_and_taking_again_is_kept(run):
    result = run('between', (READABILITY, '(s->active||!phone_review_arrived(s))', 's->active'))
    assert result['wrong'][0] > 0, result


def test_a_scale_that_looks_authored_at_the_end_of_our_pass_is_still_given_back(run):
    result = run('after', (READABILITY, 'if(phone_review_queued(s,1,s->before[2],s->before[3]))', 'if(0)'))
    assert result['wrong'][0] > 0, result


def test_the_size_of_the_family_members_is_given_back(run):
    result = run('family', ('mobile_phone_ui200_a.inc', 'if(phone_review_save(node))phone_review_size(cpu,node,137,28);', 'phone_review_size(cpu,node,137,28);'))
    assert result['wrong'][0] > 0 and 'CITIZEN_ELEMENT' in ''.join(result['first']), result


def test_a_widget_off_the_screen_keeps_its_record(run):
    # Off the screen is not gone (test_ui_tables.py has the same for sizes that no scale change touches).
    result = run('off_screen', ('mobile_controls.c', 'if(!handle||rd64(handle))return 0;', 'if(!handle||(rd64(handle)&&rd64(rd64(handle)+0x230)))return 0;'))
    assert result['lost'] == 2, result


def test_a_docked_text_gets_the_size_of_its_parent_back(run):
    dock = 'if(s->undocked){call_value(cpu,UINT64_C(0x140EC39C0),node,s->saved_dock);s->undocked=0;}'
    result = run('dock_first', (READABILITY, dock, ''), (READABILITY, '        phone_review_size(cpu,node,v[4],v[5]);\n        /* A field', f'        {dock}\n        phone_review_size(cpu,node,v[4],v[5]);\n        /* A field'))
    assert result['wrong'][0] > 0, result
    result = run('dock_live', ('mobile_phone_ui200_a.inc', 'if(saved&&!saved->dock_known){saved->saved_dock', 'if(saved&&!saved->undocked){saved->saved_dock'))
    assert result['wrong'][0] > 0, result


def test_a_move_by_the_engine_is_not_taken_for_ours(run):
    result = run('thrown', (READABILITY, 'if(s->position_owned)phone_review_place(', 'if(s->position_owned||!phone_review_same(s->before,s->after[0],s->after[1]))phone_review_place('))
    assert result['thrown'] > 0, result
