"""Offline F1 header-fit and narrative backing fixture in the production UI walk."""
from pathlib import Path
import os
import subprocess


def test_mobile_f1_layout():
    root = Path(__file__).resolve().parents[1]
    from windows_host import mobile_controls_fixture
    result = mobile_controls_fixture(root, 'tests/mobile_controls_fixture.c', 'mobile-f1', '--g2',
                                     fixture_properties={'debug.fp.dilemma': '1f'})
    if result is None:
        exe = '/tmp/fp-f1-layout-fixture'
        command = ['cc', '-std=c11', '-D_GNU_SOURCE', '-O2',
                   '-Inative/runtime64', '-Iandroid/host',
                   'tests/mobile_controls_fixture.c', 'android/host/mobile_controls.c',
                   '-lm', '-o', exe]
        run = [exe, '--g2']
        if os.name == 'nt':
            cwd = '/mnt/' + root.drive[0].lower() + root.as_posix()[2:]
            command = ['wsl', '--cd', cwd] + command
            run = ['wsl'] + run
        subprocess.run(command, cwd=root, check=True, capture_output=True, text=True)
        result = subprocess.run(run, cwd=root, check=True, capture_output=True, text=True)
    assert '"f1_economy_header_cases":192' in result.stdout
    assert '"f1_narrative_quad":true' in result.stdout
    assert '"f1_disable_and_ui100_restore":true' in result.stdout
    assert '"g2_readability":true' in result.stdout
    assert '"newsflash_hud_phase_ownership":true' in result.stdout
    assert '"newsflash_hud_slot":true' in result.stdout
    assert '"resident_motion_replay":true' in result.stdout
