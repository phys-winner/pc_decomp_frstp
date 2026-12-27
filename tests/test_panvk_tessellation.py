"""Execute the actual PanVK startup block, including its command-line buffer guards."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class PanvkTessellation(unittest.TestCase):
    def test_startup_policy(self):
        source = (ROOT / 'android/host/win64.c').read_text(encoding='utf8')
        marker = source.index('/* Pixel 8 GiB / PanVK')
        start = source.rindex('    {', 0, marker)
        end = source.index('    image_base=image;', marker)
        block = source[start:end]
        harness = r'''
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
static int fixture_setenv(const char *name,const char *value,int overwrite){
    if(!overwrite&&getenv(name))return 0;return _putenv_s(name,value);
}
#define setenv fixture_setenv
#endif
#define PROP_VALUE_MAX 92
static const char *driver, *property;
static unsigned row;
enum { FP_SETTING_TESSELLATION=34 };
static unsigned fp_port_setting_get(unsigned id){assert(id==34);return row;}
static char command_line[192], full_command_line[288];
static const char *mock_getenv(const char *key) {
    assert(!strcmp(key,"FROSTPUNK_VULKAN_DRIVER")); return driver;
}
#define getenv mock_getenv
static int __system_property_get(const char *key,char *value) {
    assert(!strcmp(key,driver&&!strcmp(driver,"turnip")?"debug.fp.turnip_tessellation":
        driver&&!strcmp(driver,"radv")?"debug.fp.radv_tessellation":"debug.fp.panvk_tessellation"));
    if(!property)return 0;
    strcpy(value,property);return (int)strlen(property);
}
static void apply(void) { BLOCK }
static void setup(const char *d,const char *p) {
    driver=d;property=p;row=0;
    strcpy(command_line,"-gfxconfig");strcpy(full_command_line,"game.exe -gfxconfig");
}
static void expect(int disabled) {
    assert((strstr(command_line,"-disableTessellation")!=NULL)==disabled);
    assert((strstr(full_command_line,"-disableTessellation")!=NULL)==disabled);
}
int main(void) {
    const char *others[]={NULL,"system","none","PanVK",""};
    for(unsigned i=0;i<sizeof(others)/sizeof(others[0]);++i){setup(others[i],NULL);apply();expect(0);}
    const char *defaults[]={NULL,"","0"};
    for(unsigned i=0;i<sizeof(defaults)/sizeof(defaults[0]);++i){
        setup("panvk",defaults[i]);apply();expect(1);
        char a[192],b[288];strcpy(a,command_line);strcpy(b,full_command_line);
        apply();assert(!strcmp(a,command_line)&&!strcmp(b,full_command_line));
    }
    setup("turnip",NULL);apply();expect(1);
    setup("turnip","1");apply();expect(0);
    setup("turnip",NULL);row=1;apply();expect(0);
    setup("panvk",NULL);row=1;apply();expect(0);
    setup("radv",NULL);apply();expect(1);
    setup("radv","1");apply();expect(0);
    setup("radv",NULL);row=1;apply();expect(0);
    setup("panvk","10");apply();expect(1);
    setup("panvk","1");apply();expect(0);
    strcat(command_line," -disableTessellation");strcat(full_command_line," -disableTessellation");
    apply();expect(1); /* Keep switch cannot override an explicit diagnostic argument. */
    for(unsigned which=0;which<2;++which){
        setup("panvk",NULL);
        char *s=which?full_command_line:command_line;size_t n=which?sizeof(full_command_line):sizeof(command_line);
        memset(s,'x',n-2);s[n-2]=0;
        char a[192],b[288];strcpy(a,command_line);strcpy(b,full_command_line);
        apply();assert(!strcmp(a,command_line)&&!strcmp(b,full_command_line));expect(0);
    }
    puts("PanVK startup: driver gate, defaults, keep switch, explicit flag, idempotency, both bounds PASS");
}
'''.replace('BLOCK', block)
        build = ROOT / 'build'
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='panvk-tessellation-', dir=build) as temporary:
            directory = Path(temporary)
            (directory / 'fixture.c').write_text(harness, encoding='utf8')
            relative = directory.relative_to(ROOT).as_posix()
            if os.name == 'nt' and shutil.which('zig'):
                exe = directory / 'fixture.exe'
                subprocess.run([shutil.which('zig'), 'cc', '-target', 'x86_64-windows-gnu', '-UNDEBUG',
                                '-std=c11', '-Wall', '-Wextra', '-Werror', str(directory / 'fixture.c'),
                                '-o', str(exe)], cwd=ROOT, check=True, capture_output=True, text=True, timeout=90)
                subprocess.run([str(exe)], cwd=ROOT, check=True, capture_output=True, text=True, timeout=90)
            else:
                if os.name == 'nt':
                    cwd = '/mnt/' + ROOT.drive[0].lower() + ROOT.as_posix()[2:]
                    prefix = ['wsl.exe', '--cd', cwd, '--']
                else:
                    prefix = []
                subprocess.run(prefix + ['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                               relative + '/fixture.c', '-o', relative + '/fixture'], cwd=ROOT, check=True)
                subprocess.run(prefix + [relative + '/fixture'], cwd=ROOT, check=True)


if __name__ == '__main__':
    unittest.main()
