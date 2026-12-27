"""Offline production technology scroll visibility regression; no device."""
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def test_technology_rect_visibility():
    from windows_host import mobile_controls_fixture
    result = mobile_controls_fixture(ROOT, 'tests/mobile_technology_rect_fixture.c', 'technology-rect')
    if result is None:
        command = ['cc', '-std=c11', '-D_GNU_SOURCE', '-O2', '-Inative/runtime64', '-Iandroid/host',
                   'tests/mobile_technology_rect_fixture.c', 'android/host/mobile_controls.c',
                   '-lm', '-o', '/tmp/fp-technology-rect-fixture']
        run = ['/tmp/fp-technology-rect-fixture']
        if os.name == 'nt':
            cwd = '/mnt/' + ROOT.drive[0].lower() + ROOT.as_posix()[2:]
            command = ['wsl', '--cd', cwd] + command
            run = ['wsl'] + run
        subprocess.run(command, cwd=ROOT, check=True, capture_output=True, text=True)
        result = subprocess.run(run, check=True, capture_output=True, text=True)
    assert '"technology_rect_visibility":true' in result.stdout
    messages = [line for line in result.stderr.splitlines() if line.startswith('FP_TECH_RECT ')]
    assert [int(line.split('shown=')[1][0]) for line in messages] == [1, 0, 1, 0, 1, 0, 1, 0, 1]
