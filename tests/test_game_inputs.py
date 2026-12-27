"""game-inputs.tsv: which files of the Steam depot may differ, and how android/app/app.c judges each row.

The C part compiles game_inputs_check_text out of app.c and runs it on a Linux host (WSL under Windows) or, with
FP_FIXTURE_SERIAL set, on that Android device.
"""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT / 'tests')]
import android_launcher  # noqa: E402
from test_custom_vulkan_driver import SERIAL, compiler, linux, shell  # noqa: E402

FIXTURE = r'''
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
static char fp_fixture_root[1024];
static int fp_fixture_open(const char *path,int flags){(void)flags;snprintf(fp_fixture_root,sizeof fp_fixture_root,"%%s",path);return 7;}
static int fp_fixture_fstatat(int fd,const char *name,struct stat *info,int flags){
    char path[2048];(void)fd;(void)flags;snprintf(path,sizeof path,"%%s/%%s",fp_fixture_root,name);return stat(path,info);
}
#define open fp_fixture_open
#define fstatat fp_fixture_fstatat
#ifndef O_DIRECTORY
#define O_DIRECTORY 0
#endif
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef AT_SYMLINK_NOFOLLOW
#define AT_SYMLINK_NOFOLLOW 0
#endif
#ifndef S_ISREG
#define S_ISREG(mode) (((mode)&_S_IFMT)==_S_IFREG)
#endif
#endif
typedef struct { char game[256], error[512]; } app_context;
static void log_text(const char *text) { printf("log %%s\n", text); }
static int fp_data_stat(const char *name, struct stat *info) { (void)name; (void)info; return 0; } /* a folder, no ZIP */
%s
int main(int argc, char **argv) {
    static char text[65536];
    app_context c = {{0}, {0}};
    (void)argc; snprintf(c.game, sizeof c.game, "GAME");
    FILE *file = fopen(argv[2], "r"); if (!file) return 2;
    text[fread(text, 1, sizeof text - 1, file)] = 0; fclose(file);
    int root = open(argv[1], O_RDONLY | O_DIRECTORY); if (root < 0) return 3;
    int ok = game_inputs_check_text(&c, root, text);
    printf("%%d|%%s\n", ok, c.error);
    return 0;
}
'''


def c_function(name):
    source = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    start = source.index('static int ' + name + '(')
    depth, at = 0, source.index('{', start)
    for at in range(at, len(source)):
        # The function's braces are balanced inside its character constants too.
        depth += {'{': 1, '}': -1}.get(source[at], 0)
        if not depth:
            return source[start:at + 1]
    raise ValueError(name)


class GameInputs(unittest.TestCase):
    def test_manifest_marks_only_files_the_port_never_opens(self):
        originals = json.loads((ROOT / 'android/game-data-originals.json').read_text())
        optional = set(android_launcher.OPTIONAL_GAME_FILES)
        rows = dict(reversed(line.split('\t')) for line in android_launcher.game_input_manifest().splitlines())
        self.assertEqual(set(rows), set(originals))
        self.assertEqual({name for name, sizes in rows.items() if sizes.startswith('?')}, optional)
        self.assertEqual(rows['Frostpunk.exe'], str(originals['Frostpunk.exe']['bytes']))
        for name in originals:
            if name.endswith(('.dat', '.idx', '.str', '.exe', '.ini')):
                self.assertNotIn(name, optional)
        self.assertEqual(android_launcher.game_data_contract()['optional_files'], sorted(optional, key=str))
        # The host serves these imports by name; nothing in the runtime names the files as files.
        sources = [path for folder in ('android/host', 'android/app', 'android/launcher', 'android/vulkan/lib', 'native/runtime64')
                   for path in (ROOT / folder).rglob('*') if path.suffix in ('.c', '.h', '.inc', '.cpp', '.java')]
        named = {name: [] for name in optional}
        for path in sources:
            text = path.read_text(encoding='utf-8', errors='replace').lower()
            for name in optional:
                if '"' + name.lower() in text:
                    named[name].append(path.name)
        self.assertEqual({name: files for name, files in named.items() if files},
                         {'AnselSDK64.dll': ['win64.c'], 'newsfeed.dll': ['win64.c']})

    def test_native_check(self):
        with tempfile.TemporaryDirectory(prefix='game-inputs-', dir=ROOT / 'build') as name:
            folder = Path(name)
            (folder / 'fixture.c').write_text(FIXTURE % c_function('game_inputs_check_text'), encoding='utf-8')
            windows_fixture = not SERIAL and os.name == 'nt' and shutil.which('zig')
            if windows_fixture:
                subprocess.run([shutil.which('zig'), 'cc', '-target', 'x86_64-windows-gnu', '-O1', '-std=gnu11',
                                '-Wall', '-Wextra', '-Werror', '-o', 'fixture.exe', 'fixture.c'],
                               cwd=folder, check=True, capture_output=True, text=True)
            else:
                compiler(folder, '-O1', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-o', 'fixture', 'fixture.c')
            where = run_in = folder if not SERIAL else '/data/local/tmp/fp-' + folder.name
            sizes = {'Frostpunk.exe': 30, 'ChromaAppInfo.xml': 9, 'common.dat': 20, 'GfxConfig.ini': 5, 'textures-s3.dat': 7}
            manifest = '?9\tChromaAppInfo.xml\n30\tFrostpunk.exe\n4,6\tGfxConfig.ini\n20,21\tcommon.dat\n*\ttextures-s3.dat\n'
            if SERIAL:
                subprocess.run(['adb', '-s', SERIAL, 'shell', 'mkdir', where], check=True)
                subprocess.run(['adb', '-s', SERIAL, 'push', str(folder / 'fixture'), where], check=True, capture_output=True)
                shell(where, 'chmod', '700', 'fixture')
            try:
                def check(rows=manifest, **changed):
                    files = {**sizes, **{key.replace('_', '.'): value for key, value in changed.items()}}
                    data = folder / 'case'
                    data.mkdir(exist_ok=True)
                    for old in data.iterdir():
                        old.unlink()
                    for file, size in files.items():
                        if size is not None:
                            (data / file).write_bytes(b'x' * size)
                    (folder / 'rows.tsv').write_text(rows, encoding='utf-8', newline='\n')
                    if SERIAL:
                        subprocess.run(['adb', '-s', SERIAL, 'shell', 'rm', '-rf', where + '/case'], check=True)
                        subprocess.run(['adb', '-s', SERIAL, 'push', str(data), str(folder / 'rows.tsv'), where], check=True, capture_output=True)
                    if windows_fixture:
                        result = subprocess.run([str(folder / 'fixture.exe'), 'case', 'rows.tsv'], cwd=folder,
                                                capture_output=True, text=True, check=True)
                    else:
                        result = shell(run_in, './fixture', 'case', 'rows.tsv')
                    lines = result.stdout.strip().split('\n')
                    ok, _, error = next(line for line in lines if re.match(r'[01]\|', line)).partition('|')
                    return ok == '1', '\n'.join([error] + [line for line in lines if not line.startswith(('log ', '0|', '1|'))]).strip(), \
                        [line[4:] for line in lines if line.startswith('log ')]
                self.assertEqual(check(), (True, '', []))
                self.assertEqual(check(ChromaAppInfo_xml=6), (True, '', ['FROSTPUNK_OPTIONAL_INPUT ChromaAppInfo.xml size=6 expected=9']))
                self.assertEqual(check(ChromaAppInfo_xml=None), (True, '', ['FROSTPUNK_OPTIONAL_INPUT ChromaAppInfo.xml size=-1 expected=9']))
                # Another executable is refused by verify_game_executable, which names its full hash.
                self.assertEqual(check(Frostpunk_exe=29), (True, '', ['FROSTPUNK_UNSUPPORTED_INPUT Frostpunk.exe size=29 expected=30']))
                self.assertEqual(check(Frostpunk_exe=29, common_dat=22)[2], ['FROSTPUNK_UNSUPPORTED_INPUT Frostpunk.exe size=29 expected=30'])
                self.assertEqual(check(Frostpunk_exe=None)[:2], (False, 'Missing game input: Frostpunk.exe'))
                self.assertEqual(check(common_dat=22)[:2], (False, 'Incorrect game input size: common.dat\nGame directory: GAME'))
                self.assertEqual(check(common_dat=21), (True, '', []))
                self.assertEqual(check(common_dat=None)[:2], (False, 'Missing game input: common.dat'))
                self.assertEqual(check(GfxConfig_ini=99), (True, '', []))
                self.assertFalse(check(GfxConfig_ini=0)[0])
                self.assertFalse(check(**{'textures-s3_dat': 0})[0])
                for broken in ('?\tChromaAppInfo.xml\n', '?x\tChromaAppInfo.xml\n', '9 ChromaAppInfo.xml\n', '?9\t../ChromaAppInfo.xml\n', ''):
                    self.assertEqual(check(broken)[:2], (False, 'Invalid game input manifest'), broken)
            finally:
                if SERIAL:
                    subprocess.run(['adb', '-s', SERIAL, 'shell', 'rm', '-rf', where], check=True)


if __name__ == '__main__':
    unittest.main()
