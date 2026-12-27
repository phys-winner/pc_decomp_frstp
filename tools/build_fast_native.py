"""Incremental native Vulkan runtime using the production release link recipe."""
from pathlib import Path
import json
import subprocess
import shutil
import sys
import android_launcher
import atomic_sites
import build_localized_apk
import build_rdvk
import build_vulkan_dev as vulkan_dev
import android_release as builder


def build(extra=()):
    ROOT = builder.ROOT
    OUT = ROOT / 'build/fast/native-runtime'
    OUT.mkdir(parents=True, exist_ok=True)
    builder.OUT = OUT
    builder.fb.COMPILE_FLAGS = [*builder.fb.COMPILE_FLAGS, *extra]
    builder.fb.LINK_FLAGS = [*builder.fb.LINK_FLAGS, *[flag for flag in extra if flag.startswith(('-Wl', '-fuse'))]]
    source_names = json.loads(builder.CANONICAL.read_text())['sources'] + builder.EXTRA_HOST
    release_host = ['android/host/' + name + '.c' for name in
                    ('fan_languages', 'guid_search_native', 'entity_walk_native', 'visibility_native', 'city_reuse')]
    archive = vulkan_dev.build_bridge(OUT)
    runtime_units = build_localized_apk.language_units(OUT)
    visibility_build = OUT / 'visibility'
    visibility_inputs = ROOT / ('build/release-' + android_launcher.VERSION[0]) / 'visibility'
    if not all((visibility_inputs / 'src' / f'recomp_funcs_{unit:04}.c').exists() for unit in (795, 822)):
        subprocess.run([sys.executable, '-X', 'utf8', '-B', str(ROOT / 'tools/fastlift.py'),
                        'build', '--jobs', '3', '--units', '795,822', '--out', str(visibility_build)], check=True)
        visibility_inputs = visibility_build
    for unit in (795, 822):
        import fastlift
        source = visibility_inputs / 'src' / f'recomp_funcs_{unit:04}.c'
        target = visibility_build / 'obj' / source.with_suffix('.o').name
        target.parent.mkdir(parents=True, exist_ok=True)
        _, status, errors, _ = fastlift.compile_unit((source, target, visibility_inputs / 'include'))
        if status:
            raise RuntimeError(errors)
    runtime_units[795] = str(visibility_build / 'obj/recomp_funcs_0795.o')
    native_hooks = {
        810: ('L_000140E92AF0', 'L_000140E92B80'),
        811: ('L_000140EA93B0',),  # the 3D view is left out of a frame (city_reuse.c)
        812: ('L_000140EB45F0',),
        822: ('L_000140F8F530',),
        823: ('L_000140F9B260',),  # temperature-mode backing before FRAME's HUD children
    }
    for unit, names in native_hooks.items():
        source = (visibility_build if unit == 822 else builder.fb.FASTLIFT) / 'obj' / f'recomp_funcs_{unit:04}.o'
        symbols = build_rdvk.symbols_of(source)
        args = []
        for name in names:
            offset, section, binding, visibility = symbols[name]
            assert binding == 'GLOBAL', (source, name)
            alias = 'fp_cpu_original_' + name
            scope = 'hidden' if visibility == 'HIDDEN' else 'default'
            args += ['--weaken-symbol=' + name, f'--add-symbol={alias}={section}:0x{offset:x},global,function,{scope}']
        target = OUT / f'recomp_funcs_{unit:04}-native.o'
        subprocess.run([str(builder.fb.BIN / 'llvm-objcopy.exe'), *args, str(source), str(target)], check=True)
        checked = build_rdvk.symbols_of(target)
        for name in names:
            assert checked[name][2] == 'WEAK' and checked['fp_cpu_original_' + name][:2] == checked[name][:2]
        runtime_units[unit] = str(target)

    atomic_manifest = atomic_sites.overlay(OUT / 'atomic')
    atomic_objects = {}
    atomic_sources = {}
    for row in atomic_manifest['units']:
        original, source = row['source'], row['overlay']
        path = Path(original)
        if 'recomp' not in path.parts:
            if original not in source_names:
                continue
            builder.SOURCE_OVERRIDE[original] = source
        else:
            key = path.parent.parent / 'objects' / path.with_suffix('.o').name
            atomic_sources[key.as_posix()] = source
    if atomic_sources:
        atomic_objects = dict(zip(atomic_sources, map(str, builder.compile_sources(list(atomic_sources.values())))))
    base_unit_objects = builder.unit_objects


    def release_unit_objects(rows):
        assert atomic_objects.keys() <= {row.replace('\\', '/') for row in rows}
        return [atomic_objects.get(Path(path).relative_to(ROOT).as_posix(), path) for path in base_unit_objects(rows)]


    builder.unit_objects = release_unit_objects
    runtime = vulkan_dev.link_runtime(OUT, archive, unit_overrides=runtime_units, host_sources=release_host)
    renderer = build_rdvk.build_lib(jobs=3)
    target = ROOT / 'build/fast/lib'
    target.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(runtime, target / runtime.name)
    shutil.copyfile(renderer, target / renderer.name)
    return target / runtime.name
