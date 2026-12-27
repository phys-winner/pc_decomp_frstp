"""A depth target larger than the bound colour target (android/vulkan/lib/context.cpp): production pass, clear and binding
methods with a mock Vulkan that keeps depth and stencil of two regions, inside and outside of the common area."""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import build_rdvk  # noqa: E402
from build_shaderlib import zig  # noqa: E402

FIXTURE = r'''
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include "objects.h"
#include "context.h"
#include "pipeline.h"
#include "compat_render.h"
namespace rdvk {
Gpu::~Gpu() {}
Gpu gpu;
Vk vk;
void log(const char*, ...) {}
[[noreturn]] void stop(const char*, ...) { abort(); }
Object::Object(Kind k) : vtable(0), kind(k) {}
void add_ref(Object* o) { ++o->refs; }
std::atomic<uint64_t> g_layout_epoch{0};

static void layout_access(VkImageLayout, bool, VkPipelineStageFlags& stage, VkAccessFlags& access) { stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT; access = 0; }
void compat_begin_pass(VkCommandBuffer, const GraphicsKey&, const VkRenderingInfo&) { abort(); }
struct Barriers { std::vector<VkImageMemoryBarrier> images; VkPipelineStageFlags src = 0, dst = 0; void flush(VkCommandBuffer) { images.clear(); } } barriers;
struct DynamicCache {} dyn;
unsigned Gpu::frame_slots() const { return 3; }
void Context::memory_checkpoint(bool) {}
void Context::open_query(Query*) {}
void Context::close_query(Query*) {}
bool Context::quad_points(quad_cover::Point (&)[6]) const { return false; }
void realize_font(Texture*, const char*) {}
CONSTANTS
METHODS

/* The depth part of prepare_draw. */
void Context::prepare_draw() {
SNIPPET
}
void Context::draw(uint32_t, uint32_t) { prepare_draw(); }

/* ---- the depth image: [region][aspect], region 0 = the area every target has, 1 = the rest of the depth target */
static constexpr long GARBAGE = -1;
static long image[2][2], tile[2][2], expected[2][2];
static bool in_pass, whole, area_rule = true; static VkAttachmentStoreOp stores;
static uint32_t W = 0, H = 0;
static unsigned seed_, step_;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s (seed %u step %u)\n", __LINE__, #x, seed_, step_); exit(1); } } while (0)
static long constant(int aspect, const VkClearDepthStencilValue& v) { return aspect ? 1000 + long(v.stencil) : 2000 + long(v.depth * 4); }
static VKAPI_ATTR void VKAPI_CALL begin(VkCommandBuffer, const VkRenderingInfo* info) {
    CHECK(!in_pass); in_pass = true;
    whole = info->renderArea.extent.width == W && info->renderArea.extent.height == H;
    if (!info->pDepthAttachment) { stores = VK_ATTACHMENT_STORE_OP_NONE; return; }
    const VkRenderingAttachmentInfo* a[2] = {info->pDepthAttachment, info->pStencilAttachment};
    stores = a[0]->storeOp;
    for (int r = 0; r < (whole ? 2 : 1); ++r) for (int i = 0; i < 2; ++i) {
        CHECK(a[i]->storeOp == stores);
        const VkAttachmentLoadOp op = a[i]->loadOp;
        tile[r][i] = op == VK_ATTACHMENT_LOAD_OP_LOAD ? image[r][i] : op == VK_ATTACHMENT_LOAD_OP_CLEAR ? constant(i, a[i]->clearValue.depthStencil) : GARBAGE;
        if (stores != VK_ATTACHMENT_STORE_OP_STORE && op != VK_ATTACHMENT_LOAD_OP_LOAD && op != VK_ATTACHMENT_LOAD_OP_NONE_EXT) image[r][i] = GARBAGE;
    }
}
static VKAPI_ATTR void VKAPI_CALL end(VkCommandBuffer) {
    CHECK(in_pass); in_pass = false;
    if (stores == VK_ATTACHMENT_STORE_OP_STORE) for (int r = 0; r < (whole ? 2 : 1); ++r) for (int i = 0; i < 2; ++i) image[r][i] = tile[r][i];
}
static bool has(VkImageAspectFlags mask, int aspect) { return mask & (aspect ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT); }
static VKAPI_ATTR void VKAPI_CALL clear_attachments(VkCommandBuffer, uint32_t, const VkClearAttachment* a, uint32_t, const VkClearRect* rect) {
    CHECK(in_pass);
    CHECK(!area_rule || whole || rect->rect.extent.width < W || rect->rect.extent.height < H);   /* Vulkan: inside of the render area */
    for (int r = 0; r < (whole ? 2 : 1); ++r) for (int i = 0; i < 2; ++i) if (has(a->aspectMask, i)) tile[r][i] = constant(i, a->clearValue.depthStencil);
}
static VKAPI_ATTR void VKAPI_CALL clear_image(VkCommandBuffer, VkImage, VkImageLayout, const VkClearDepthStencilValue* v, uint32_t, const VkImageSubresourceRange* range) {
    CHECK(!in_pass);
    for (int r = 0; r < 2; ++r) for (int i = 0; i < 2; ++i) if (has(range->aspectMask, i)) image[r][i] = constant(i, *v);
}
struct Test {
    static void read(Context& c, Texture& t) {   /* a copy of the depth image */
        c.end_pass();
        c.transition(&t, VkImageSubresourceRange{t.aspect, 0, 1, 0, 1}, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        for (int r = 0; r < 2; ++r) for (int i = 0; i < 2; ++i) CHECK(image[r][i] == expected[r][i]);
    }
};
}  // namespace rdvk
using namespace rdvk;

int main(int argc, char**) {
    area_rule = argc < 2;   /* an argument: only the contents count */
    vk.vkCmdBeginRendering = begin; vk.vkCmdEndRendering = end;
    vk.vkCmdClearAttachments = clear_attachments; vk.vkCmdClearDepthStencilImage = clear_image;
    unsigned long partial = 0, draws = 0, reads = 0;
    for (seed_ = 0; seed_ < 6000; ++seed_) {
        std::mt19937 rng(seed_);
        auto pick = [&](unsigned n) { return unsigned(rng() % n); };

        Context c;
        W = 1212; H = 540;
        Texture depth(Kind::Texture2D), color[2] = {Texture(Kind::Texture2D), Texture(Kind::Texture2D)};
        depth.width = W; depth.height = H; depth.aspect = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
        depth.mips = depth.layers = depth.samples = 1; depth.layouts.assign(1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        depth.shader_read = seed_ % 4 == 3;   /* an ordinary target: folded clears */
        View dsv(Kind::Dsv), rtv[2] = {View(Kind::Rtv), View(Kind::Rtv)};
        dsv.texture = &depth; dsv.width = W; dsv.height = H; dsv.range = VkImageSubresourceRange{depth.aspect, 0, 1, 0, 1};
        for (int i = 0; i < 2; ++i) {
            Texture& t = color[i]; t.width = i ? (seed_ & 4 ? W : 882) : W; t.height = i ? (seed_ & 4 ? 270 : 552) : H; t.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
            t.mips = t.layers = t.samples = 1; t.layouts.assign(1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            rtv[i].texture = &t; rtv[i].width = t.width; rtv[i].height = t.height; rtv[i].range = VkImageSubresourceRange{t.aspect, 0, 1, 0, 1};
        }
        gpu.caps.load_store_none = seed_ & 1;
        memset(image, 0, sizeof(image)); memset(expected, 0, sizeof(expected)); in_pass = false;
        long next = 10000; int bound = -1;
        for (step_ = 0; step_ < 24; ++step_) {
            switch (pick(6)) {
                case 0: { bound = int(pick(3)); View* target = bound < 2 ? &rtv[bound] : nullptr; c.set_targets(1, &target, &dsv); break; }
                case 1: { c.set_targets(0, nullptr, nullptr); bound = -1; break; }
                case 2: case 3: {
                    const unsigned flags = 1 + pick(3); const VkClearDepthStencilValue v{float(pick(5)) / 4, pick(200)};
                    c.clear_dsv(&dsv, flags, v.depth, uint8_t(v.stencil));
                    for (int r = 0; r < 2; ++r) for (int i = 0; i < 2; ++i) if (flags & (1u << i)) expected[r][i] = constant(i, v);
                    break;
                }
                case 4: {
                    if (bound < 0) break;
                    DepthState state; d3d::DEPTH_STENCIL_DESC& d = state.desc; d = {};
                    d.DepthEnable = pick(2); d.DepthWriteMask = d.DepthEnable && pick(2); d.DepthFunc = pick(2) ? 4 : 2;
                    d.StencilEnable = pick(2); d.StencilWriteMask = 255; d.FrontFace = {1, 1, pick(2) ? 3u : 1u, 8}; d.BackFace = {1, 1, 1, 8};
                    c.set_depth(&state, 1);
                    c.draw(3, 0);
                    const bool area_whole = whole; CHECK(in_pass); CHECK(area_whole == (bound != 1));
                    partial += !area_whole; ++draws;
                    const bool tests[2] = {d.DepthEnable && (d.DepthWriteMask || d.DepthFunc != 4 || expected[0][0] != 2004), bool(d.StencilEnable)};
                    const bool writes[2] = {d.DepthEnable && d.DepthWriteMask, d.StencilEnable && d.FrontFace.StencilPassOp == 3};
                    for (int r = 0; r < (area_whole ? 2 : 1); ++r) for (int i = 0; i < 2; ++i) {
                        if (tests[i]) CHECK(tile[r][i] == expected[r][i]);
                        if (writes[i]) { CHECK(stores == VK_ATTACHMENT_STORE_OP_STORE); tile[r][i] = expected[r][i] = next + r * 2 + i; }
                    }
                    next += 4;
                    c.set_depth(nullptr, 0);
                    break;
                }
                default: Test::read(c, depth); ++reads;
            }
        }
        Test::read(c, depth);
        c.set_targets(0, nullptr, nullptr);
    }
    printf("RDVK_DEPTH_AREA draws=%lu partial=%lu reads=%lu PASS\n", draws, partial, reads);
}
'''

def body(source, signature):
    start = source.index(signature)
    pos = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[pos] == '{') - (source[pos] == '}')
        pos += 1
    return source[start:pos]

def fixture(source):
    names = ['bool is_depth_texture(', 'bool writable_attachment_layout(', 'VkImageLayout depth_view_layout(', 'void Context::set_depth(',
             'void Context::set_targets(', 'void Context::transition(', 'void Context::transition_view(', 'bool Context::lean_texture(',
             'bool Context::lean_view(', 'bool Context::lean_bound(', 'void Context::lean_needs(', 'void Context::lean_materialize(',
             'void Context::sweep_attachments(', 'void Context::begin_pass(', 'void Context::end_pass(', 'void Context::clear_dsv(']
    constants = source[source.rindex('enum', 0, source.index('D_TOPOLOGY = ')):]
    constants = constants[:constants.index(';') + 1]
    start = re.search(r'    if \(lean_bound\(\)\) \{\n        uint8_t tests, writes;', source).start()
    snippet = source[start:source.index('else barriers.flush(cmd_);\n\n', start)] + 'else barriers.flush(cmd_);'
    return (FIXTURE.replace('CONSTANTS', constants).replace('METHODS', '\n'.join(body(source, name) for name in names))
            .replace('SNIPPET', snippet).replace('struct Test {', 'struct PipelineCache {').replace('Test::read', 'PipelineCache::read'))

def run(source, name, *arguments):
    out = ROOT / 'build/rdvk-depth-area-test'
    out.mkdir(parents=True, exist_ok=True)
    unit, binary = out / (name + '.cpp'), out / (name + '.exe')
    unit.write_text(fixture(source), encoding='utf-8')
    built = subprocess.run([zig(), 'c++', '-target', 'x86_64-windows-gnu', '-std=c++17', '-O1', '-w', '-DVK_NO_PROTOTYPES', '-DVK_USE_PLATFORM_ANDROID_KHR',
                            *['-I' + str(p) for p in build_rdvk.lib_includes()], str(unit), '-o', str(binary)],
                           capture_output=True, text=True, timeout=300)
    assert not built.returncode, (built.stdout + built.stderr)[:6000]
    return subprocess.run([str(binary), *arguments], capture_output=True, text=True, timeout=120)

def test_rdvk_depth_area():
    source = (ROOT / 'android/vulkan/lib/context.cpp').read_text(encoding='utf-8')
    checked = run(source, 'current')
    assert not checked.returncode and 'PASS' in checked.stdout, checked.stdout + checked.stderr
    print(checked.stdout.strip())
    # Without the size rule the fixture has to find stale contents outside of the common area.
    rule = re.search(r'dsv_partial_ \|= [^;]+;', source)[0]
    broken = run(source.replace(rule, ';'), 'without-the-rule', 'contents')
    assert broken.returncode and 'expected' in broken.stdout, broken.stdout
    print('without the rule:', broken.stdout.strip())

if __name__ == '__main__':
    test_rdvk_depth_area()
