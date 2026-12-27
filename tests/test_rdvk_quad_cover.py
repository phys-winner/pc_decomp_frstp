"""Load elision of fully overwritten passes (android/vulkan/lib/quad_cover.h): the coverage proof, and the properties of
the named shaders in the packaged shader library (skipped when the library was not built here)."""
import re
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from leaf_probe import windows_toolchain  # noqa: E402

HEADER = ROOT / 'android/vulkan/lib/quad_cover.h'
INPUT = ROOT / 'build/vulkan-native/shaderlib/dxbc-input.bin'
MOV, MUL, MAD, ADD, DISCARD, RET = 54, 56, 50, 0, 13, 62


def fnv1a64(blob):
    h = 1469598103934665603   # shaderlib.h
    for b in blob:
        h = (h ^ b) * 0x100000001b3 & 0xffffffffffffffff
    return h


def chunks(blob):
    count, = struct.unpack_from('<I', blob, 28)
    for i in range(count):
        at, = struct.unpack_from('<I', blob, 32 + 4 * i)
        yield blob[at:at + 4], blob[at + 8:at + 8 + struct.unpack_from('<I', blob, at + 4)[0]]


def signature(data):
    """(name, system value, register, mask, never-written mask) of every element."""
    count, = struct.unpack_from('<I', data)
    for i in range(count):
        name, _, value, _, register, mask, rw = struct.unpack_from('<5IBB', data, 8 + 24 * i)
        yield data[name:data.index(b'\0', name)].decode(), value, register, mask, rw


def instructions(data):
    words = struct.unpack('<%dI' % (len(data) // 4), data)
    at = 2
    while at < words[1]:
        op, length = words[at] & 0x7ff, words[at] >> 24 & 0x7f
        if op == 53:   # custom data
            length = words[at + 1]
        yield op, words[at:at + length]
        at += length


def test_coverage():
    out = ROOT / 'build/rdvk-quad-cover-test'
    out.mkdir(parents=True, exist_ok=True)
    binary = out / 'test.exe'
    bins, env = windows_toolchain()
    built = subprocess.run([str(bins / 'cl.exe'), '/nologo', '/W3', '/O2', '/EHsc', '/std:c++20', '/I' + str(HEADER.parent),
                            str(ROOT / 'tests/rdvk_quad_cover_test.cpp'), '/Fo' + str(out / 'test.obj'), '/Fe' + str(binary)],
                           env=env, capture_output=True, text=True, timeout=100)
    assert not built.returncode, built.stdout + built.stderr
    checked = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60)
    assert not checked.returncode, checked.stdout + checked.stderr
    print(checked.stdout.strip())


def test_shaders():
    if not INPUT.is_file():
        print('RDVK_QUAD_COVER shaders: skipped, no', INPUT.name)
        return
    names = {n: int(v, 16) for n, v in re.findall(r'constexpr uint64_t (\w+) = (0x[0-9a-f]+)ull', HEADER.read_text(encoding='utf-8'))}
    assert set(names) == {'VS_DIRECT', 'VS_MATRIX', 'PS_BLUR', 'PS_COPY'}
    data, at, found = INPUT.read_bytes(), 0, {}
    while at < len(data):
        size, = struct.unpack_from('<I', data, at + 4)
        blob = data[at + 8:at + 8 + size]
        at += 8 + (size + 3 & ~3)
        for name, value in names.items():
            if fnv1a64(blob) == value:
                found[name] = dict(chunks(blob))
    assert set(found) == set(names), 'missing: %s' % (set(names) - set(found))
    for name, parts in found.items():
        code = list(instructions(parts.get(b'SHEX') or parts[b'SHDR']))
        out = list(signature(parts[b'OSGN']))
        body = [(op, words) for op, words in code if op < 88 or op > 106]   # without declarations
        if name.startswith('PS'):
            assert len(out) == 1 and out[0][2:] == (0, 15, 0), (name, out)       # o0.xyzw, no component left out
            assert DISCARD not in [op for op, _ in code], name
        else:
            position = [e for e in out if e[1] == 1]
            assert len(position) == 1 and position[0][2] == 0 and position[0][3] == 15, (name, out)
            writes = [(op, words) for op, words in body if len(words) > 2 and words[1] >> 12 & 0xff == 2 and words[2] == 0]
            if name == 'VS_DIRECT':                                                 # mov o0.xy, v0.xyxx; mov o0.zw, l(0,0,0,1)
                assert [op for op, _ in writes] == [MOV, MOV], writes
                first, second = writes[0][1], writes[1][1]
                assert first[1] >> 4 & 15 == 3 and first[3] >> 12 & 0xff == 1 and first[4] == 0 and first[3] >> 4 & 15 == 4, first
                assert second[1] >> 4 & 15 == 12 and second[-2:] == (0, 0x3f800000), second
            else:                                                                   # mul r0; mad r0; mad r0; add o0, r0, cb2[3]
                assert [op for op, _ in body[:4]] == [MUL, MAD, MAD, ADD] and [op for op, _ in writes] == [ADD], [op for op, _ in body]
    print('RDVK_QUAD_COVER shaders=%d PASS' % len(found))


if __name__ == '__main__':
    test_coverage()
    test_shaders()
