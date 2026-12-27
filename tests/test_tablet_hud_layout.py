"""Exercise the production HUD walk across tablet/phone aspects and live scale changes."""
import os
from pathlib import Path
import subprocess


def test_tablet_hud_layout():
    root = Path(__file__).resolve().parents[1]
    from windows_host import mobile_controls_fixture
    result = mobile_controls_fixture(root, 'tests/mobile_controls_fixture.c', 'tablet-hud', '--tablet-hud')
    if result is None:
        exe = '/tmp/fp-tablet-hud-fixture'
        command = ['cc', '-std=c11', '-D_GNU_SOURCE', '-O2',
                   '-Inative/runtime64', '-Iandroid/host',
                   'tests/mobile_controls_fixture.c', 'android/host/mobile_controls.c',
                   '-lm', '-o', exe]
        run = [exe, '--tablet-hud']
        if os.name == 'nt':
            cwd = '/mnt/' + root.drive[0].lower() + root.as_posix()[2:]
            command = ['wsl', '--cd', cwd] + command
            run = ['wsl'] + run
        subprocess.run(command, cwd=root, check=True, capture_output=True, text=True)
        result = subprocess.run(run, cwd=root, check=True, capture_output=True, text=True)
    assert '"tablet_hud":true' in result.stdout
