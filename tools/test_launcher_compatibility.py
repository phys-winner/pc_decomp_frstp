"""Run tests/FrostpunkCompatibilityTest.java on one Android device with app_process.

The launcher classes, assets and driver probe under test come from a fast build folder (`fastbuild.py dex`), not
from the installed app, whose data stays untouched; the device needs any version of the port installed for its
native libraries.
"""
import argparse
import os
from pathlib import Path
import subprocess
import uuid
import zipfile
import fastbuild as build


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--serial', required=True)
    parser.add_argument('--fast', type=Path, default=build.FAST, help='folder of the fast build to test')
    args = parser.parse_args()
    out = build.ROOT / 'build/launcher-tests' / ('compatibility-' + uuid.uuid4().hex[:12])
    classes, dex = out / 'classes', out / 'dex'
    classes.mkdir(parents=True)
    dex.mkdir()
    platform = build.SDK / 'platforms/android-37.2/android.jar'
    subprocess.run([str(build.JAVA.parent / 'javac.exe'), '--release', '8', '-encoding', 'UTF-8', '-nowarn', '-cp',
                    str(platform) + os.pathsep + str(args.fast / 'java/classes'), '-d', str(classes),
                    str(build.ROOT / 'tests/FrostpunkCompatibilityTest.java')], check=True)
    subprocess.run([str(build.JAVA), '-cp', str(build.BUILD_TOOLS / 'lib/d8.jar'), 'com.android.tools.r8.D8',
                    '--min-api', '30', '--lib', str(platform), '--output', str(dex), str(args.fast / 'dex/classes.dex'),
                    *map(str, classes.rglob('*.class'))], check=True)
    adb = [str(build.SDK / 'platform-tools/adb.exe'), '-s', args.serial]
    remote, data = '/data/local/tmp/fp-' + out.name, '/data/local/tmp/frostpunk-compatibility-' + out.name
    # aapt2 on Windows writes backslashes into the asset names; zipfile reads them as '/', like the APK packaging does.
    with zipfile.ZipFile(args.fast / 'launcher/resources.apk') as source, zipfile.ZipFile(out / 'assets.apk', 'w') as target:
        for item in source.infolist():
            target.writestr(item.filename, source.read(item))
    files = {'classes.dex': dex / 'classes.dex', 'assets.apk': out / 'assets.apk',
             'libportprobe.so': args.fast / 'lib/libportprobe.so'}
    subprocess.run(adb + ['shell', 'mkdir', '-p', remote], check=True)
    try:
        for name, path in files.items():
            subprocess.run(adb + ['push', str(path), remote + '/' + name], check=True, capture_output=True)
        result = subprocess.run(adb + ['shell', 'env', 'CLASSPATH=' + remote + '/classes.dex', 'app_process', '/system/bin',
                                       'com.frostpunk.staticrecomp.launcher.FrostpunkCompatibilityTest', data,
                                       remote + '/assets.apk', remote + '/libportprobe.so'],
                                capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=180)
    finally:
        subprocess.run(adb + ['shell', 'rm', '-rf', remote, data])
    (out / 'stdout.txt').write_text(result.stdout, encoding='utf-8')
    (out / 'stderr.txt').write_text(result.stderr, encoding='utf-8')
    if result.returncode or 'PASS:' not in result.stdout:
        raise SystemExit(result.stdout[-3000:] + result.stderr[-4000:] + '\nFAILED, see ' + str(out))
    print(result.stdout[-5000:])
    print('proof', out)


if __name__ == '__main__':
    main()
