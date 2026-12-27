"""Property test of the depth-stencil elision of the native Vulkan renderer (android/vulkan/lib/depth_lean.h)."""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from leaf_probe import windows_toolchain  # noqa: E402


def test_rdvk_depth_lean():
    out = ROOT / 'build/rdvk-depth-lean-test'
    out.mkdir(parents=True, exist_ok=True)
    binary = out / 'test.exe'
    bins, env = windows_toolchain()
    built = subprocess.run([str(bins / 'cl.exe'), '/nologo', '/W3', '/O2', '/EHsc', '/std:c++20', '/I' + str(ROOT / 'android/vulkan/lib'),
                            str(ROOT / 'tests/rdvk_depth_lean_test.cpp'), '/Fo' + str(out / 'test.obj'), '/Fe' + str(binary)],
                           env=env, capture_output=True, text=True, timeout=100)
    assert not built.returncode, built.stdout + built.stderr
    checked = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60)
    assert not checked.returncode, checked.stdout + checked.stderr
    print(checked.stdout.strip())


if __name__ == '__main__':
    test_rdvk_depth_lean()
