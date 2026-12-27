"""Check settings defaults and persistence on the host, or an explicitly selected device."""
import argparse
import json,subprocess,os,shutil
from fastbuild import CLANG,ROOT
from fastlift import port_settings_patch
from test_android_render_scale import function
from test_android_touch_controls import extract
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--serial')
parser.add_argument('--host',action='store_true',help='Compile and execute the native fixture using host cc (WSL on Windows)')
parser.add_argument('--compile-only',action='store_true')
parser.add_argument('--windows',action='store_true',help='Compile and execute the native fixture for this Windows PC, without WSL or a device')
args=parser.parse_args()
if not args.serial and not args.compile_only and not args.host and not args.windows:parser.error('select --host, --windows, --compile-only, or --serial')
out=ROOT/'build/mobile-20261103/port-settings-test'
out.parent.mkdir(parents=True,exist_ok=True)
source=ROOT/'build/fast/mobile-objects/recomp_funcs_0807.c'
(out.parent/'render_defaults_production.inc').write_text(function(source.read_text(),'140E5C1A0'))
options_source=ROOT/'build/fast/port-objects/recomp_funcs_0959.c'
options_text=port_settings_patch(options_source.read_text())
(out.parent/'frame_options_production.inc').write_text(extract(options_text,'static int fp_label_matches(')+extract(options_text,'static void fp_output_labels('))
# The regenerated unit takes the frame limit row from port_frame_limit.inc, once, and routes both arrows through it.
assert port_settings_patch(options_text)==options_text and options_text.count('#include "port_frame_limit.inc"')==1
assert 'static void fp_frame_options(' not in options_text and options_text.count('fp_frame_limit_step(c,')==2
if args.windows:
 from leaf_probe import windows_toolchain
 shim=out.parent/'windows-headers';shim.mkdir(exist_ok=True)
 for name in ('unistd.h','pthread.h'):(shim/name).write_text('#include "windows_posix_shim.h"\n')
 bins,env=windows_toolchain();program=out.with_name(out.name+'-windows.exe')
 def compiled(source,name):
  target=out.parent/(name+'.obj')
  subprocess.run([str(CLANG),'--target=x86_64-pc-windows-msvc','-O2','-std=c11','-w','-include',str(ROOT/'tests/windows_posix_shim.h'),'-I'+str(shim),
   '-I'+str(ROOT/'tests'),'-I'+str(ROOT/'android/host'),'-I'+str(ROOT/'native/runtime64'),'-I'+str(out.parent),'-c',str(source),'-o',str(target)],cwd=ROOT,check=True,env=env)
  return target
 def run(*objects):
  subprocess.run([str(bins/'link.exe'),'/nologo','/subsystem:console',*map(str,objects),'libcmt.lib','oldnames.lib','/out:'+str(program)],check=True,env=env)
  return subprocess.run([str(program)],cwd=out.parent,capture_output=True,text=True,timeout=60)
 fixture=compiled('tests/port_settings_fixture.c','port_settings_fixture');production=(ROOT/'android/host/port_settings.c').read_text(encoding='utf-8')
 checked=run(fixture,compiled('android/host/port_settings.c','port_settings'))
 assert not checked.returncode,checked.stderr[-2000:]
 result=json.loads(checked.stdout);assert result['success'];print(json.dumps(result))
 # The same fixture must notice a wrong default, a choice that is not read or not written, and a value that is no option.
 variants=[('getter','return (int)atomic_load_explicit(&pause_city_reuse','return (int)atomic_load_explicit(&pause_low_fps'),
   ('old key','sscanf(line, "pause_low_fps=%u"','sscanf(line, "pause_optimization=%u"')]
 for key,default in (('pause_low_fps',0),('pause_city_reuse',1)):
  row='FP_SETTING_'+key.upper()
  variants+=[(key+' default','atomic_store(&%s, %d);'%(key,default),'atomic_store(&%s, %d);'%(key,1-default)),
   (key+' load','sscanf(line, "%s=%%u"'%key,'sscanf(line, "other=%u"'),(key+' save','n%s=%%u'%key,'nother=%u'),
   (key+' range',row+' && value <= 1',row),(key+' file range','"%s=%%u", &value) == 1 && value <= 1'%key,'"%s=%%u", &value) == 1'%key)]
 for name,before,after in variants:
  assert production.count(before)==1,name
  variant=out.parent/'port_settings_variant.c';variant.write_text(production.replace(before,after),encoding='utf-8')
  failed=run(fixture,compiled(variant,'port_settings_variant'))
  for folder in out.parent.glob('fp-settings-*'):shutil.rmtree(folder)
  assert failed.returncode and '(row)' in failed.stderr,(name,failed.stderr[-500:])
 print('port settings: %d wrong variants of rows 35 and 36 rejected'%len(variants))
 raise SystemExit(0)
if args.host:
 prefix=['wsl.exe','--cd','/mnt/'+ROOT.drive[0].lower()+ROOT.as_posix()[2:],'--'] if os.name=='nt' else []
 host=out.relative_to(ROOT).as_posix()+'-host'
 subprocess.run(prefix+['cc','-O2','-std=c11','-pthread','-Iandroid/host','-Inative/runtime64','-I'+out.parent.relative_to(ROOT).as_posix(),
  'tests/port_settings_fixture.c','android/host/port_settings.c','-lm','-o',host],cwd=ROOT,check=True)
 subprocess.run(prefix+[host],cwd=ROOT,check=True)
 raise SystemExit(0)
subprocess.run([str(CLANG),'--target=aarch64-linux-android30','-O2','-std=c11','-Wl,-z,max-page-size=16384','-I'+str(ROOT/'android/host'),
 '-I'+str(ROOT/'native/runtime64'),'-I'+str(out.parent),
 str(ROOT/'tests/port_settings_fixture.c'),str(ROOT/'android/host/port_settings.c'),'-o',str(out)],check=True)
if args.compile_only:
 print(json.dumps(dict(success=True,binary=out.relative_to(ROOT).as_posix(),executed=False)))
 raise SystemExit(0)
adb=['adb','-s',args.serial];remote='/data/local/tmp/fp-port-settings-test'
subprocess.run(adb+['push',str(out),remote],check=True,capture_output=True)
try:
 subprocess.run(adb+['shell','chmod','700',remote],check=True)
 result=json.loads(subprocess.check_output(adb+['shell',remote]));assert result['success']
 out.with_suffix('.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result))
finally:subprocess.run(adb+['shell','rm','-f',remote],check=True)
