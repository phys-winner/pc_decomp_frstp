"""Offline Q36 qualification: host Vulkan stubs, legacy shaders and interface lowering. No device I/O."""
import argparse
import concurrent.futures
import json
from pathlib import Path
import struct
import subprocess

import build_rdvk
import build_shaderlib as shaders
import fastbuild


def checked(command):
    result = subprocess.run(list(map(str, command)), capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stdout + result.stderr)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, default=shaders.ROOT / 'build/relay-1128/r36-shaderlib')
    parser.add_argument('--build', action='store_true')
    args = parser.parse_args()
    work = args.work.resolve()
    if args.build:
        with shaders.profile(True, work):
            shaders.build()
    with shaders.profile(True, work):
        validation = shaders.validate()
        if validation['failed']:
            raise RuntimeError('Compatibility shader validation failed')
    versions = set()
    kills = 0
    for _, code in shaders.variants((work / 'rdvk_shaderlib.bin').read_bytes()):
        words = struct.unpack('<%dI' % (len(code) // 4), code)
        versions.add(words[1])
        at = 5
        while at < len(words):
            count, op = words[at] >> 16, words[at] & 65535
            if not count:
                raise RuntimeError('Zero-length instruction')
            if op == 5380 or op == 17 and words[at + 1] == 5379:
                raise RuntimeError('Demote escaped compatibility compilation')
            kills += op == 252
            at += count
    if versions != {0x00010300} or not kills:
        raise RuntimeError('Wrong compatibility shader profile')
    repeat = work / 'determinism-raw.bin'
    checked([work / 'rdvk_shaderc.exe', work / 'dxbc-input.bin', repeat])
    raw_sha = shaders.sha(work / 'rdvk_shaderlib-raw.bin')
    if shaders.sha(repeat) != raw_sha:
        raise RuntimeError('Host translator is not byte deterministic')
    executable = work / 'compat-test.exe'
    checked([shaders.zig(), 'c++', '-target', 'x86_64-windows-gnu', '-std=c++17', '-O0',
             '-DVK_NO_PROTOTYPES', '-DVK_USE_PLATFORM_ANDROID_KHR',
             *['-I' + str(p) for p in build_rdvk.lib_includes()],
             shaders.ROOT / 'tests/rdvk_compat_test.cpp',
             shaders.ROOT / 'android/vulkan/lib/compat_render.cpp',
             shaders.ROOT / 'android/vulkan/lib/shader_interface.cpp', '-o', executable])
    checked([executable])
    corpus = work / 'interfaces'
    corpus.mkdir(exist_ok=True)
    rows = []
    for shader in shaders.parse((work / 'rdvk_shaderlib.bin').read_bytes()):
        if shader['stage'] == 16:
            for i, variant in enumerate(shader['variants']):
                rows.append(('%016x-%d' % (shader['hash'], i), variant['spirv']))

    def widen(row):
        name, code = row
        source, target = corpus / (name + '.spv'), corpus / (name + '-wide.spv')
        source.write_bytes(code)
        checked([executable, source, target])
        checked([fastbuild.NDK / 'shader-tools/windows-x86_64/spirv-val.exe', '--target-env', 'vulkan1.1', target])
        return 1

    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        widened = sum(pool.map(widen, rows))
    report = dict(shaders_valid=validation['valid'], widened_valid=widened, host_tests=True,
                  raw_sha256=raw_sha, deterministic=True, spirv='1.3', kill_instructions=kills, demote_instructions=0,
                  modern_sha256=shaders.sha(shaders.ROOT / 'build/vulkan-native/shaderlib/rdvk_shaderlib.bin'))
    (work / 'tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
