"""Execute production font creation/backing/view methods with mock Vulkan; no device."""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import build_rdvk
from build_shaderlib import zig


def body(source, signature):
    start = source.index(signature)
    pos = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[pos] == "{") - (source[pos] == "}")
        pos += 1
    return source[start:pos]


def test_font_lazy():
    out = ROOT / "build/relay-1129b/w2c-tests"
    out.mkdir(parents=True, exist_ok=True)
    source = (ROOT / "android/vulkan/lib/objects.cpp").read_text()
    names = ["uint32_t create_texture(", "uint32_t allocate_texture_image(Texture* t, VkFormat extra_view) {",
             "bool store_font_upload(", "void realize_font(", "void bind_font(", "VkImageViewType srv_view_type(",
             "VkFormat texture_view_format(", "VkImageView make_image_view(", "const char* view_type_name(",
             "void ensure_font_view(", "VkImageView view_of_type(", "uint32_t create_srv("]
    context = (ROOT / "android/vulkan/lib/context.cpp").read_text()
    context_names = ["bool is_depth_texture(", "void Context::set_srv(", "void Context::transition(", "uint32_t Context::map(",
                     "void Context::unmap(", "void Context::update_subresource(",
                     "void Context::copy_resource(", "void Context::copy_region("]
    # Keep the complete production methods; only external services are mocked.
    fixture = out / "font_fixture.cpp"
    fixture.write_text((ROOT / "tests/rdvk_font_lazy_fixture.inc").read_text() + "\n" +
                       "\n".join(body(source, name) for name in names) + "\n" +
                       "\n".join(body(context, name) for name in context_names) + "\n}\n" +
                       (ROOT / "tests/rdvk_font_lazy_main.inc").read_text())
    exe = out / "font_fixture.exe"
    command = [zig(), "c++", "-target", "x86_64-windows-gnu", "-std=c++17", "-O1", "-UNDEBUG",
               "-DVK_NO_PROTOTYPES", "-DVK_USE_PLATFORM_ANDROID_KHR",
               *["-I" + str(p) for p in build_rdvk.lib_includes()], str(fixture), "-o", str(exe)]
    result = subprocess.run(command, capture_output=True, text=True)
    log = result.stdout + result.stderr
    assert result.returncode == 0, log
    for mode in ["default", "off"]:
        result = subprocess.run([str(exe), mode], capture_output=True, text=True)
        log += mode + ": " + result.stdout + result.stderr
        assert result.returncode == 0, log
    (out / "font-results.txt").write_text(log)
    print(log)



def test_font_task_identity():
    out = ROOT / "build/relay-1129b/w2c-tests"
    out.mkdir(parents=True, exist_ok=True)
    source = (ROOT / "android/vulkan/lib/engine.cpp").read_text()
    functions = source[source.index("struct FontTaskSource"):source.index("template <class T> T* object")]
    fixture = out / "font_identity.cpp"
    fixture.write_text(r'''#include <cassert>
#include <cstdint>
#include <mutex>
#include <thread>
#include <unordered_map>
#include "rdvk_hooks.h"
struct CPU { uint64_t rcx=0,rax=0; };
struct Host { void (*original[256])(CPU*); } storage;
static Host* host=&storage;
thread_local uint64_t font_creation_owner=0;
thread_local uint32_t font_creation_page=0;
''' + functions + r'''
static unsigned executed=0;
static void constructor(CPU* c) { c->rax=c->rcx; }
static void executor(CPU*) {
    assert(font_creation_owner==0xabc&&font_creation_page==1); ++executed;
}
static void untagged(CPU*) { assert(!font_creation_owner); ++executed; }
static void destroy(CPU*) {}
static void font_body(CPU*) {
    CPU small;small.rcx=0x100;font_texture_ctor(&small);
    CPU large;large.rcx=0x200;font_texture_ctor(&large);
    assert(font_creation_page==2);
    std::thread worker([&] {
        assert(!font_creation_owner);font_texture_execute(&large);
        assert(!font_creation_owner&&font_creation_page==0);
    });worker.join();
    font_texture_destroy(&small);
    assert(font_tasks.empty());
    // Unrelated work executed inside a font wait must not inherit the font's identity.
    host->original[RDVK_HOOK_FONT_TEXTURE_EXECUTE]=untagged;
    CPU ordinary;ordinary.rcx=0x300;font_texture_execute(&ordinary);
    assert(font_creation_owner==0xabc&&font_creation_page==2);
}
int main() {
    host->original[RDVK_HOOK_FONT_REALIZE]=font_body;
    host->original[RDVK_HOOK_FONT_TEXTURE_CTOR]=constructor;
    host->original[RDVK_HOOK_FONT_TEXTURE_EXECUTE]=executor;
    host->original[RDVK_HOOK_FONT_TEXTURE_DESTROY]=destroy;
    font_creation_owner=0xdef;font_creation_page=77;
    CPU font;font.rcx=0xabc;font_realize(&font);
    assert(font_creation_owner==0xdef&&font_creation_page==77&&executed==2&&font_tasks.empty());
    puts("PASS production font hooks: cross-thread queued task identity, actual page index, scope restoration, unrelated work, cancellation cleanup");
}
''')
    exe = out / "font_identity.exe"
    command = [zig(), "c++", "-target", "x86_64-windows-gnu", "-std=c++17", "-O1", "-UNDEBUG",
               "-I" + str(ROOT / "build/vulkan-native/hooks"), str(fixture), "-o", str(exe)]
    result = subprocess.run(command, capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr
    result = subprocess.run([str(exe)], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr
    (out / "font-identity-results.txt").write_text(result.stdout + result.stderr)
    print(result.stdout)


if __name__ == "__main__":
    test_font_lazy()
    test_font_task_identity()
