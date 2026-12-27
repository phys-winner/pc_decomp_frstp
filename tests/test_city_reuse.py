"""The rule 'may the city be reused in this frame': every case of the request, and one wrong variant of the rule for each."""
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from leaf_probe import windows_toolchain  # noqa: E402

WORK = ROOT / 'build/city-reuse-test'
# (wrong variant, the case that has to notice it, text of the rule, replacement)
WRONG = [
    ('clock', 'clock starts', '!f->clock_stopped ? FP_CITY_CLOCK :', ''),
    ('state', 'overlay, event, weather, another city: a state value', 'memcmp(rule->state, f->state, sizeof(rule->state)) ? FP_CITY_STATE :', ''),
    ('view', 'camera moves', 'fp_city_view_moved(rule, f) ? FP_CITY_VIEW :', ''),
    ('two places', 'camera moves', 'i < FP_CITY_PLACES; ++i)', 'i < 6; ++i)'),
    ('half the turns', 'camera turns', 'i < FP_CITY_TURNS; ++i)', 'i < 16; ++i)'),
    ('no number', 'camera without a number', '!(fabsf(f->place[i] - rule->place[i]) <= FP_CITY_VIEW_SLACK * f->reach)', 'fabsf(f->place[i] - rule->place[i]) > FP_CITY_VIEW_SLACK * f->reach'),
    ('no slack', 'camera creeps on', '#define FP_CITY_VIEW_SLACK 5e-5f', '#define FP_CITY_VIEW_SLACK 0.0f'),
    ('much slack', 'camera creeps on', '#define FP_CITY_VIEW_SLACK 5e-5f', '#define FP_CITY_VIEW_SLACK 5e-4f'),
    ('slack from frame to frame', 'camera creeps on', 'if (reason == FP_CITY_VIEW) {', '{'),
    ('camera glides', 'camera glides', 'f->camera_busy ? FP_CITY_CAMERA :', ''),
    ('input', 'selection, outline fades in', '!f->menu && now < f->input_ns + FP_CITY_INPUT_NS ? FP_CITY_INPUT :', ''),
    ('input time', 'selection, outline fades in', '#define FP_CITY_INPUT_NS UINT64_C(2000000000)', '#define FP_CITY_INPUT_NS UINT64_C(100000000)'),
    ('tool', 'tool in the hand', 'f->tool ? FP_CITY_TOOL :', ''),
    ('half the state', 'overlay, event, weather, another city: a state value', 'f->state, sizeof(rule->state)) ?', 'f->state, sizeof(rule->state) / 2) ?'),
    ('settings', 'settings: the last state value', 'f->state, sizeof(rule->state)) ?', 'f->state, sizeof(rule->state) - 8) ?'),
    ('settling', 'a change settles', '#define FP_CITY_SETTLE_NS UINT64_C(1000000000)', '#define FP_CITY_SETTLE_NS UINT64_C(400000000)'),
    ('frames in flight', 'clock starts', '#define FP_CITY_SETTLE_NS UINT64_C(1000000000)\n', '#define FP_CITY_SETTLE_NS UINT64_C(1)\n#undef FP_CITY_SETTLE_FRAMES\n#define FP_CITY_SETTLE_FRAMES 0u\n#define FP_CITY_SKIP\n'),
    ('world map', 'world map', 'f->map ? FP_CITY_MAP :', ''),
    ('loading', 'loading', 'f->loading ? FP_CITY_LOADING :', ''),
    ('no city', 'no city', '!f->city ? FP_CITY_NONE :', ''),
    ('screen', 'photo mode, save list', 'f->screen ? FP_CITY_SCREEN :', ''),
    ('off', 'switched off', '!f->on ? FP_CITY_OFF :', ''),
    ('hidden', 'behind a covering screen', 'f->hidden ? FP_CITY_HIDDEN :', ''),
    ('kept picture', 'the renderer lost its picture', 'kept == rule->number ? FP_CITY_REUSE : FP_CITY_PICTURE', 'FP_CITY_REUSE'),
    ('menu input', 'full-screen menu', '!f->menu && now <', 'now <'),
    ('same number', 'clock starts', 'if (!++rule->number) rule->number = 1;', 'rule->number = 1;'),
    ('wrap', 'counter of the pictures wraps', 'if (!++rule->number) rule->number = 1;', '++rule->number;'),
]


def build(name, header):
    folder = WORK / name.replace(' ', '-')
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'city_reuse.h').write_text(header, encoding='utf-8')
    exe = folder / 'fixture.exe'
    bins, env = windows_toolchain()
    built = subprocess.run([str(bins / 'cl.exe'), '/nologo', '/W3', '/std:c11', '/I' + str(folder), str(ROOT / 'tests/city_reuse_fixture.c'),
                            '/Fo' + str(folder / 'fixture.obj'), '/Fe' + str(exe)], env=env, capture_output=True, text=True, timeout=60)
    assert not built.returncode, built.stdout + built.stderr
    done = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
    return done.returncode, done.stdout.strip()


def variant(row):
    name, case, old, new = row
    header = (ROOT / 'android/host/city_reuse.h').read_text(encoding='utf-8')
    if '#define FP_CITY_SKIP' in new:
        header = header.replace('#define FP_CITY_SETTLE_FRAMES 20u\n', '')
        new = new.replace('#undef FP_CITY_SETTLE_FRAMES\n', '')
    assert header.count(old) == 1, (name, header.count(old))
    code, text = build(name, header.replace(old, new))
    return name, code != 0 and ('FAIL %s:' % case) in text, text


def test_rule():
    code, text = build('real', (ROOT / 'android/host/city_reuse.h').read_text(encoding='utf-8'))
    assert code == 0, text
    print(text)


def test_wrong_variants():
    with ThreadPoolExecutor(6) as pool:
        rows = list(pool.map(variant, WRONG))
    for name, caught, text in rows:
        print('%-18s %s' % (name, text))
    assert all(caught for _, caught, _ in rows), [r for r in rows if not r[1]]


if __name__ == '__main__':
    test_rule()
    test_wrong_variants()
    print('PASS test_city_reuse: %d wrong variants rejected' % len(WRONG))
