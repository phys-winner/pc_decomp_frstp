"""The start gate of the game's Vulkan drivers on the PC: no phone, made-up drivers (startup_gpu_fixture.c).

1. android/dxvk/startup_gpu.c for both providers: Vulkan 1.3 drivers, system drivers below 1.3 with and without the needs of
   the renderer's 1.1 profile, drivers with a row of their own, and the reason a refusal names.
2. The launcher's driver check gives the same verdict as the game for every made-up system driver (start_gate_agreement.c).
3. A verdict other than "ok" disables the launcher's system row with its reason, and no start uses that row by default
   (the real methods of FrostpunkDevice.java and Renderers.java with small stand-ins). tests/FrostpunkCompatibilityTest.java
   checks the same with the whole launcher on a device.
"""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import android_launcher  # noqa: E402
import build_shaderlib  # noqa: E402
import fastbuild  # noqa: E402

INCLUDES = ['android/gpu', 'android/dxvk', 'native/runtime64', 'reference/dxvk/include/vulkan/include', 'tests']
# What the probe takes from Android besides Vulkan; nothing of it runs for the system driver.
STAND_INS = {
    'dlfcn.h': '#pragma once\nstatic inline void *dlopen(const char *n, int f) { (void)n; (void)f; return 0; }\n'
               'static inline void *dlsym(void *l, const char *n) { (void)l; (void)n; return 0; }\n'
               'static inline char *dlerror(void) { return ""; }\nstatic inline int dlclose(void *l) { (void)l; return 0; }\n'
               '#define RTLD_NOW 2\n#define RTLD_LOCAL 0\n#define RTLD_GLOBAL 256\n',
    'sys/sysmacros.h': '#pragma once\n#define major(d) ((unsigned)(d) >> 8)\n#define minor(d) ((unsigned)(d) & 255)\n'
                       '#define _SC_PAGESIZE 39\nstatic inline long sysconf(int n) { (void)n; return 4096; }\n',
}

ROWS = r"""
import java.util.*;
public class Rows {
    static class Context { }
    static class Spec { static class Mode { String id; Mode(String id) { this.id = id; } String driverKey() { return id.equals("vulkan") ? "stock" : id.substring(7); } } }
    static class Renderers {
        static class Status {
            final Spec.Mode mode; final boolean available, verified; final String reason;
            Status(Spec.Mode mode, boolean available, boolean verified, String reason) { this.mode = mode; this.available = available; this.verified = verified; this.reason = reason; }
        }
        @RENDERERS@
    }
    static class FrostpunkDevice {
        @REQUIRES@
        static String text(Context context, String key, Object... values) { return key + Arrays.toString(values); }
        static boolean yes(Map<String, String> report, String driver, String key) { return "1".equals(report.get(driver + "." + key)); }
        static boolean nativeMode(Spec.Mode mode) { return true; }
        static String profileProblem(Map<String, String> report, Spec.Mode mode) { return null; }
        @JUDGE@
    }
    static String start(Map<String, String> report, String... extra) { return start(false, report, extra); }
    static String start(boolean explicit, Map<String, String> report, String... extra) {
        for (String line : extra) report.put(line.substring(0, line.indexOf('=')), line.substring(line.indexOf('=') + 1));
        List<Renderers.Status> rows = new ArrayList<>();
        for (String id : new String[]{"vulkan", "vulkan-turnip"}) {
            Spec.Mode mode = new Spec.Mode(id);
            rows.add(FrostpunkDevice.judge(new Context(), mode, report, new Renderers.Status(mode, true, true, null)));
        }
        String effective = Renderers.effective("vulkan", rows, "vulkan", explicit);
        return effective + (rows.get(0).available ? "" : " | " + rows.get(0).reason);
    }
    static void same(String actual, String expected) { if (!actual.equals(expected)) throw new AssertionError(actual + " instead of " + expected); }
    public static void main(String[] args) {
        Map<String, String> old = new HashMap<>();
        start(old, "stock.status=missing", "stock.api=1.1.128", "stock.nativeCompat=1", "stock.startGate=ok", "turnip.status=ok");
        for (String token : FrostpunkDevice.NATIVE_REQUIRES) old.put("turnip." + token, "1");
        /* Vulkan 1.1 is experimental: Turnip by default, the system driver by choice; 1.3 is the usual default. */
        same(start(new HashMap<>(old)), "vulkan-turnip");
        same(start(true, new HashMap<>(old)), "vulkan");
        Map<String, String> current = new HashMap<>(old);
        for (String token : FrostpunkDevice.NATIVE_REQUIRES) current.put("stock." + token, "1");
        same(start(current, "stock.api=1.3.128"), "vulkan");
        same(start(new HashMap<>(old), "stock.nativeCompat=0", "stock.startGate=features", "stock.startMissing=vulkanMemoryModel,shaderDrawParameters"),
            "vulkan-turnip | features[vulkanMemoryModel, shaderDrawParameters]");
        /* The gate's verdict counts even where every single feature line looks fine. */
        for (String gate : new String[]{"software", "driver", "bgra", "no_texture_format"})
            same(start(new HashMap<>(old), "stock.startGate=" + gate), "vulkan-turnip | " + gate + "[]");
        same(start(new HashMap<>(old), "stock.startGate=features", "stock.startMissing=Vulkan 1.3"), "vulkan-turnip | features[Vulkan 1.3]");
        System.out.println("ROWS a refused system driver is disabled with its reason and never the default PASS");
    }
}
"""


def method(source, declaration):
    match = re.search(r'^    ' + re.escape(declaration) + r'[^\n]*\{.*?^    }', source, re.M | re.S)
    assert match, declaration
    return match.group()


class StartGate(unittest.TestCase):
    def setUp(self):
        self.folder = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.folder, True)

    def run_c(self, name, sources, *flags):
        exe = self.folder / (name + '.exe')
        command = [build_shaderlib.zig(), 'cc', '-std=gnu11', '-O1', '-UNDEBUG', *flags, *['-I' + str(ROOT / d) for d in INCLUDES],
                   *[str(ROOT / s) for s in sources], '-o', str(exe)]
        if os.name == 'nt':
            command[2:2] = ['-target', 'x86_64-windows-gnu']
        built = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(built.returncode, 0, built.stderr[-3000:])
        result = subprocess.run([str(exe)], cwd=self.folder, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout[-3000:] + result.stderr[-1000:])
        self.assertIn('PASS', result.stdout)
        print(result.stdout.strip())

    def test_gate(self):
        for name, flags in (('system', ['-DFP_GPU_SYSTEM=1']), ('turnip', []),
                            ('system-1.3-only', ['-DFP_GPU_SYSTEM=1', '-DFP_SYSTEM_VULKAN_1_1=0'])):
            with self.subTest(provider=name):
                self.run_c(name, ['tests/startup_gpu_fixture.c', 'android/dxvk/startup_gpu.c'], '-Wall', '-Werror', *flags)

    def test_launcher_agrees(self):
        native = ROOT / 'android/launcher-base/native'
        shutil.copytree(native, self.folder / 'probe')
        for name, text in STAND_INS.items():
            (self.folder / 'probe' / name).parent.mkdir(exist_ok=True)
            (self.folder / 'probe' / name).write_text(text)
        jni = next(android_launcher.ndk_root().glob('toolchains/llvm/prebuilt/*/sysroot/usr/include/jni.h'))
        shutil.copy2(jni, self.folder / 'probe/jni.h')
        source = self.folder / 'probe/vulkan_probe.c'
        source.write_text(android_launcher.probe_text((native / 'vulkan_probe.c').read_text(encoding='utf-8')), encoding='utf-8')
        for allowed in '10':
            with self.subTest(system_vulkan_1_1=allowed):
                self.run_c('agreement' + allowed, ['tests/start_gate_agreement.c', 'android/dxvk/startup_gpu.c'], '-DFP_GPU_SYSTEM=1',
                           '-DFP_SYSTEM_VULKAN_1_1=' + allowed, '-I' + str(source.parent), '-DPROBE_SOURCE="' + source.as_posix() + '"')

    def test_refused_driver_is_no_default(self):
        device = (ROOT / 'android/launcher/FrostpunkDevice.java').read_text(encoding='utf-8')
        renderers = (ROOT / 'android/launcher-base/android/src/port/launcher/Renderers.java').read_text(encoding='utf-8')
        text = ROWS.replace('@REQUIRES@', re.search(r'static final String\[\] NATIVE_REQUIRES = [^;]*;', device).group())
        text = text.replace('@JUDGE@', method(device, 'static Renderers.Status judge('))
        text = text.replace('@RENDERERS@', '\n'.join(method(renderers, 'static ' + name) for name in ('Status status(', 'String effective(', 'int apiVersion(')))
        (self.folder / 'Rows.java').write_text(text, encoding='utf-8')
        java = Path(fastbuild.JAVA)
        for command in ([java.with_name('javac' + java.suffix), '-encoding', 'UTF-8', 'Rows.java'], [java, '-cp', '.', 'Rows']):
            result = subprocess.run([str(c) for c in command], cwd=self.folder, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr[-3000:])
        self.assertIn('PASS', result.stdout)
        print(result.stdout.strip())


if __name__ == '__main__':
    unittest.main()
