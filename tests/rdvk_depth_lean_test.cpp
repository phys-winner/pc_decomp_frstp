/* Random pass sequences: every draw must see the depth and stencil a device that always loads and stores would show,
 * and everything outside of a pass must read the same image.  Contents are symbolic (one version number per aspect). */
#include "depth_lean.h"
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace rdvk::depth_lean;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s (seed %u step %d)\n", __LINE__, #x, seed, step); exit(1); } } while (0)
struct Image { long v[2]; };                       /* what each aspect holds; UNDEFINED marks garbage */
static const long UNDEFINED = -1;
static long cleared(int aspect, float depth, uint8_t stencil) { return aspect ? 1000 + stencil : 2000 + long(depth * 4); }
int main() {
    long light = 0, full = 0, restarts = 0;
    for (unsigned seed = 0; seed < 4000; ++seed) {
        std::mt19937 rng(seed);
        auto pick = [&](int n) { return int(rng() % unsigned(n)); };
        const bool load_none = seed & 1;
        Contents c; Pass pass; bool in_pass = false, restarted = false;
        Image real{{0, 0}}, memory = real, tile{{UNDEFINED, UNDEFINED}};
        long next = 10000; bool wrote[2] = {};
        int step = 0;
        auto start = [&](bool want_full) {
            Ops ops = begin(c, pass, want_full, load_none);
            for (int i = 0; i < 2; ++i) {
                wrote[i] = ops.load[i] == Load::Clear || ops.load[i] == Load::DontCare;
                tile.v[i] = ops.load[i] == Load::Load ? memory.v[i] : ops.load[i] == Load::Clear ? cleared(i, c.depth, c.stencil) : UNDEFINED;
            }
            in_pass = true; ++(want_full ? full : light);
        };
        auto finish = [&] {
            for (int i = 0; i < 2; ++i) {   /* STORE_OP_NONE keeps the image unless the pass wrote the attachment */
                if (pass.full) memory.v[i] = tile.v[i];
                else if (wrote[i]) memory.v[i] = UNDEFINED;
            }
            end(c, pass); in_pass = false; restarted = false;
        };
        for (step = 0; step < 300; ++step) {
            int what = pick(10);
            if (what == 0) { if (in_pass) finish(); }
            else if (what <= 2) {
                uint8_t aspects = uint8_t(1 + pick(3)); float d = pick(4) ? 1.0f : 0.5f; uint8_t s = uint8_t(pick(2));
                for (int i = 0; i < 2; ++i) if (aspects >> i & 1) { real.v[i] = cleared(i, d, s); if (in_pass) { tile.v[i] = real.v[i]; wrote[i] = true; } }
                clear(c, in_pass ? &pass : nullptr, aspects, d, s);
            } else if (what == 3 && !in_pass) {    /* a copy or a readback */
                for (int i = 0; i < 2; ++i) if (!(c.memory >> i & 1)) { CHECK(c.known >> i & 1); memory.v[i] = cleared(i, c.depth, c.stencil); }
                c.memory = BOTH;
                CHECK(memory.v[0] == real.v[0] && memory.v[1] == real.v[1]);
            } else {
                if (!in_pass) start(pick(3) == 0);
                uint32_t func = pick(3) ? 4 : 2;
                uint8_t tests = uint8_t(pick(4)), writes = pick(4) ? 0 : uint8_t(1 + pick(3));
                if ((tests & DEPTH) && !(writes & DEPTH) && depth_passes(c, func)) {
                    CHECK(func == 8 || real.v[0] == cleared(0, 1.0f, 0));   /* the skipped test could not have failed */
                    tests &= uint8_t(~DEPTH);
                }
                if (!draw(c, pass, tests, writes)) {
                    CHECK(!pass.full && pass.needed && !restarted);
                    finish(); start(true); restarted = true; ++restarts;
                    CHECK(draw(c, pass, tests, writes));
                }
                for (int i = 0; i < 2; ++i) if ((tests | writes) >> i & 1) CHECK(tile.v[i] == real.v[i]);
                for (int i = 0; i < 2; ++i) if (writes >> i & 1) { real.v[i] = tile.v[i] = next++; wrote[i] = true; }
            }
            CHECK(in_pass || (c.known | c.memory) == BOTH);
            for (int i = 0; i < 2; ++i) if (!in_pass && (c.memory >> i & 1)) CHECK(memory.v[i] == real.v[i]);
        }
    }
    /* The learned hint: a pass that ran full without need goes back to light, one that needed it stays full. */
    unsigned seed = 0; int step = 0; Contents c; Pass p;
    clear(c, nullptr, BOTH, 1.0f, 0); begin(c, p, true, true); CHECK(draw(c, p, 0, 0) && !p.needed); end(c, p);
    begin(c, p, true, true); clear(c, &p, STENCIL, 1.0f, 0); CHECK(draw(c, p, STENCIL, 0) && !p.needed && draw(c, p, STENCIL, STENCIL) && p.needed); end(c, p);
    begin(c, p, false, true); CHECK(!draw(c, p, STENCIL, 0) && p.needed);
    printf("RDVK_DEPTH_LEAN sequences=4000 light=%ld full=%ld restarts=%ld PASS\n", light, full, restarts);
}
