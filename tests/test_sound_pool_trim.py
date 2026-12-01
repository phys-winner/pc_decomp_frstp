"""Run the actual host helper against Linux mmap/madvise; no device access."""
from pathlib import Path
import shlex
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def test_sound_pool_trim():
    path = '/mnt/' + ROOT.drive[0].lower() + ROOT.as_posix()[2:]
    command = ('cd ' + shlex.quote(path) + ' && cc -std=c11 -O1 -UNDEBUG -pthread '
               '-Iandroid/host -Inative/runtime64 -Iandroid/vulkan tests/sound_pool_trim_fixture.c '
               '-o build/relay-1129b/w2c-tests/sound_fixture && build/relay-1129b/w2c-tests/sound_fixture')
    (ROOT / 'build/relay-1129b/w2c-tests').mkdir(parents=True, exist_ok=True)
    result = subprocess.run(['wsl', '--', 'bash', '-lc', command], capture_output=True, text=True)
    log = result.stdout + result.stderr
    (ROOT / 'build/relay-1129b/w2c-tests/sound-results.txt').write_text(log)
    assert result.returncode == 0, log
    assert 'pages_released=2' in log
    assert 'status=busy' in log and 'status=invalid' in log
    print(log)


if __name__ == '__main__':
    test_sound_pool_trim()
