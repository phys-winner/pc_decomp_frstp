"""Host Java coverage for appended-session startup headers and persistent context parsing."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]

def test_native_session_header(tmp_path):
    source = (ROOT / 'android/app/CrashReport.java').read_text(encoding='utf-8')
    helper = source[source.index('final class NativeLogHeader'):]
    imports = 'import java.io.*; import java.nio.file.*; import java.nio.charset.*;\n'
    (tmp_path / 'NativeLogHeader.java').write_text(imports + helper, encoding='utf-8')
    fixture = r'''import java.io.*; import java.nio.file.*; import java.nio.charset.*;
class HeaderTest {
 public static void main(String[] args) throws Exception {
  File file = new File(args[0]);
  String old = "APK_NATIVE_MAIN host_api=1 old\nFP_TESSELLATION row=old\n";
  String current = "APK_NATIVE_MAIN host_api=1 current\n";
  String log = old + current + "startup\n".repeat(90)
    + "FP_TESSELLATION row=0 forced=0 flag=1\nRDVK_ACTIVE library=rdvk\n"
    + "FROSTPUNK_VULKAN_DRIVER active=turnip requested=turnip\n"
    + "frame\n".repeat(50000) + "x".repeat(20000) + "\n";
  Files.writeString(file.toPath(), log);
  String header = NativeLogHeader.read(file);
  assert !header.contains("row=old");
  assert header.contains(current.trim());
  assert header.contains("flag=1");
  assert header.contains("RDVK_ACTIVE");
  assert header.contains("active=turnip");
  assert header.getBytes(StandardCharsets.UTF_8).length < 8300;
  assert header.lines().count() <= 61;
  Files.writeString(file.toPath(), log + "APK_NATIVE_MAIN host_api=1 newest\n");
  header = NativeLogHeader.read(file);
  assert header.contains("newest") && !header.contains("flag=1");
  Files.writeString(file.toPath(), "no session\n");
  assert !NativeLogHeader.read(file).contains("no session");
 }
}'''
    (tmp_path / 'HeaderTest.java').write_text(fixture, encoding='utf-8')
    subprocess.run(['javac', str(tmp_path / 'NativeLogHeader.java'), str(tmp_path / 'HeaderTest.java')], check=True, capture_output=True, text=True)
    subprocess.run(['java', '-ea', '-cp', str(tmp_path), 'HeaderTest', str(tmp_path / 'native.log')], check=True, capture_output=True, text=True)


def test_failure_record_context(tmp_path):
    source = (ROOT / 'android/launcher-base/android/src/port/launcher/RendererFailure.java').read_text(encoding='utf-8')
    fields = source[source.index('final class RendererFailure'):source.index('    static File file(')]
    parse = source[source.index('    static RendererFailure parse('):source.index('    static RendererFailure read(')]
    java = 'import java.util.*;\n' + fields + parse + '}\n'
    java += '''class State {
      static long getLong(Properties p, String k, long fallback) {
        return Long.parseLong(p.getProperty(k, "" + fallback));
      }
    }
    class RecordTest {
      public static void main(String[] args) {
        String base = "port-renderer-failure 1\\npid=42\\nkind=lost\\nrenderer=vulkan-turnip\\n"
          + "time_ms=123\\nsince_present_ms=900000\\nreason=vkQueueSubmit: VK_ERROR_DEVICE_LOST (-4)\\n";
        String context = "RDVK_LOST_CONTEXT tessellation=row=0 forced=0 flag=1 TU_DEBUG=unset\\n"
          + "RDVK_LOST_CONTEXT last_submit=123 last_completed=120 query_pools=2\\n";
        RendererFailure failure = RendererFailure.parse(base + context);
        assert failure.pid == 42 && failure.sincePresent == 900000;
        assert failure.kind.equals("lost") && failure.renderer.equals("vulkan-turnip");
        assert failure.reason.equals("vkQueueSubmit: VK_ERROR_DEVICE_LOST (-4)");
        assert failure.diagnostics.equals(context);
        assert RendererFailure.parse(base).diagnostics.isEmpty();
        assert RendererFailure.parse("bad") == null;
      }
    }'''
    path = tmp_path / 'RecordTest.java'
    path.write_text(java, encoding='utf-8')
    subprocess.run(['javac', str(path)], check=True, capture_output=True, text=True)
    subprocess.run(['java', '-ea', '-cp', str(tmp_path), 'RecordTest'], check=True, capture_output=True, text=True)
