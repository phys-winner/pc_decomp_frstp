"""Exercise native late-snapshot/queued-position feedback in the real UI walk."""
from pathlib import Path
import os
import subprocess


def test_construction_caption_replay():
    root = Path(__file__).resolve().parents[1]
    from windows_host import mobile_controls_fixture
    result = mobile_controls_fixture(root, 'tests/mobile_controls_fixture.c', 'phone-caption', '--construction-captions')
    if result is None:
        exe = '/tmp/fp-caption-replay-fixture'
        command = ['cc', '-std=c11', '-D_GNU_SOURCE', '-O2',
                   '-Inative/runtime64', '-Iandroid/host',
                   'tests/mobile_controls_fixture.c', 'android/host/mobile_controls.c',
                   '-lm', '-o', exe]
        run = [exe, '--construction-captions']
        if os.name == 'nt':
            cwd = '/mnt/' + root.drive[0].lower() + root.as_posix()[2:]
            command = ['wsl', '--cd', cwd] + command
            run = ['wsl'] + run
        subprocess.run(command, cwd=root, check=True, capture_output=True)
        result = subprocess.run(run, cwd=root, check=True, capture_output=True)
    stdout = result.stdout.decode() if isinstance(result.stdout, bytes) else result.stdout
    assert '"construction_caption_replay_120_frames":true' in stdout
    assert '"disable_restores_authored_slot":true' in stdout
