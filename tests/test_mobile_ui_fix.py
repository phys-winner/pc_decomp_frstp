"""Run the actual shared parser with host and Android property readers."""
from pathlib import Path
import os
import subprocess


def test_shared_ui_disable_mask():
    root = Path(__file__).resolve().parents[1]
    for android in (False, True):
        command = ['cc', '-std=c11', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror']
        if android:
            command += ['-D__ANDROID__']
        exe = '/tmp/fp-ui-mask-android' if android else '/tmp/fp-ui-mask-host'
        command += ['tests/mobile_ui_fix_fixture.c', '-o', exe]
        if os.name == 'nt':
            cwd = '/mnt/' + root.drive[0].lower() + root.as_posix()[2:]
            command = ['wsl', '--cd', cwd] + command
            run = ['wsl', exe]
        else:
            run = [exe]
        subprocess.run(command, cwd=root, check=True, capture_output=True, text=True)
        result = subprocess.run(run, cwd=root, check=True, capture_output=True, text=True)
        assert '23 independent fixes' in result.stdout
