"""First page of the law book: the wait before a new law stays visible at an interface scale above 100 %."""
from pathlib import Path

import pytest

from windows_host import mobile_controls_fixture, zig_on_windows


def test_wait_before_a_new_law_stands_above_the_caption():
    if not zig_on_windows():
        pytest.skip('zig is needed for the host build')
    root = Path(__file__).resolve().parents[1]
    result = mobile_controls_fixture(root, 'tests/mobile_controls_fixture.c', 'law-cooldown', '--law-cooldown')
    assert '"law_cooldown":true' in result.stdout
