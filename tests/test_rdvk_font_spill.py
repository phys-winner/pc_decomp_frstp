"""Exercise real POSIX file I/O and production first-bind realization without a device."""
from pathlib import Path
import shlex
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/relay-1129b/w2c2-tests"
sys.path.insert(0, str(ROOT / "tools"))
import build_rdvk


def linux(path):
    path = Path(path).resolve()
    return "/mnt/" + path.drive[0].lower() + path.as_posix()[2:]


def run(command, log):
    result = subprocess.run(["wsl", "--", "bash", "-lc", command], capture_output=True, text=True)
    (OUT / log).write_text(result.stdout + result.stderr, encoding="utf-8")
    assert result.returncode == 0, result.stdout + result.stderr
    return result.stdout


def test_spill_file():
    OUT.mkdir(parents=True, exist_ok=True)
    cache = OUT / "private-cache"
    cache.mkdir(exist_ok=True)
    command = ("cd " + shlex.quote(linux(ROOT)) + " && c++ -std=c++17 -O2 -UNDEBUG -pthread "
               "-Wall -Wextra -Iandroid/vulkan/lib tests/rdvk_font_spill_fixture.cpp "
               "-o build/relay-1129b/w2c2-tests/font_spill")
    run(command, "compile.log")
    for mode in ("default", "off", "openfail"):
        print(run(shlex.quote(linux(OUT / "font_spill")) + " " + mode + " " +
                  shlex.quote(linux(cache)), "spill-" + mode + ".log"))
        assert not (cache / "rdvk-font-spill.bin").exists()


def test_spill_renderer():
    # Extract the complete production bodies, using the established external Vulkan mocks.
    # Existing fixtures/tests and check-vk.sh are left unchanged.
    from test_rdvk_font_lazy import body
    OUT.mkdir(parents=True, exist_ok=True)
    cache = OUT / "private-cache"
    cache.mkdir(exist_ok=True)
    objects = (ROOT / "android/vulkan/lib/objects.cpp").read_text()
    names = ["uint32_t create_texture(", "uint32_t allocate_texture_image(Texture* t, VkFormat extra_view) {",
             "bool store_font_upload(", "void realize_font(", "void bind_font(", "VkImageViewType srv_view_type(",
             "VkFormat texture_view_format(", "VkImageView make_image_view(", "const char* view_type_name(",
             "void ensure_font_view(", "VkImageView view_of_type(", "uint32_t create_srv("]
    context = (ROOT / "android/vulkan/lib/context.cpp").read_text()
    context_names = ["void Context::set_srv(", "void Context::transition(", "uint32_t Context::map(",
                     "void Context::unmap(", "void Context::update_subresource(",
                     "void Context::copy_resource(", "void Context::copy_region("]
    main = (ROOT / "tests/rdvk_font_lazy_main.inc").read_text()
    main = main.replace("using namespace rdvk;", "using namespace rdvk;\n"
                        "assert(argc == 3); assert(FontPageStore::configure_spill(argv[2], true));")
    main = main.replace("g_ctx.set_srv(PS,0,v);", "FontPageStore::spill_checkpoint();\n"
                        "if (!off) assert(t->font_store->spilled() && t->font_store->bytes() == 0);\n"
                        "g_ctx.set_srv(PS,0,v);")
    source = OUT / "font_spill_renderer.cpp"
    source.write_text((ROOT / "tests/rdvk_font_lazy_fixture.inc").read_text() + "\n" +
                      "\n".join(body(objects, name) for name in names) + "\n" +
                      "\n".join(body(context, name) for name in context_names) + "\n}\n" + main)
    includes = " ".join("-I" + shlex.quote(linux(path)) for path in build_rdvk.lib_includes())
    exe = OUT / "font_spill_renderer"
    run("c++ -std=c++17 -O1 -UNDEBUG -pthread -DVK_NO_PROTOTYPES -DVK_USE_PLATFORM_ANDROID_KHR " +
        includes + " " + shlex.quote(linux(source)) + " -o " + shlex.quote(linux(exe)), "renderer-compile.log")
    for mode in ("default", "off"):
        print(run(shlex.quote(linux(exe)) + " " + mode + " " + shlex.quote(linux(cache)),
                  "renderer-" + mode + ".log"))
