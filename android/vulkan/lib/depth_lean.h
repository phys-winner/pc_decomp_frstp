/* Depth-stencil targets no shader can read: a render pass loads and stores them only when a draw of it needs that.
 *
 * The interface draws into the output image with a D24S8 target bound and changes targets around every element
 * (alpha mask, glass blur): 80-310 passes a frame on the HUD of a late city, the law book and the technology tree.
 * Its depth stays at the value of the frame's clear, and most passes never touch the stencil, yet every pass loaded
 * and stored both on a tiled GPU.
 *
 * Exact by construction.  `known` says that an aspect equals one constant (a whole-image clear nothing drew over);
 * `memory` says that the image holds it.  Between passes an aspect is known or in memory.  A pass starts light (nothing
 * loaded, nothing stored) or full; a draw that needs more than a light pass has restarts the pass full, before it
 * wrote anything.  The caller starts a pass full when the same pass of the previous frame needed it. */
#pragma once
#include <cstdint>

namespace rdvk::depth_lean {
enum : uint8_t { DEPTH = 1, STENCIL = 2, BOTH = 3 };
enum class Load : uint8_t { Load, Clear, None, DontCare };
enum class Store : uint8_t { Store, None };

struct Contents {
    uint8_t known = 0, memory = BOTH;
    float depth = 1.0f;
    uint8_t stencil = 0;
};
struct Pass {
    bool full = false;
    bool needed = false;   /* a light pass would not have been enough */
    uint8_t valid = 0;     /* aspects the pass can test against */
    uint8_t light = 0;     /* the same for a light pass, to learn `needed` in a full one */
};
struct Ops { Load load[2]; Store store; };   /* load[0] depth, load[1] stencil */

/* A whole-image clear: inside `pass`, or outside of any (null). */
inline void clear(Contents& c, Pass* pass, uint8_t aspects, float depth, uint8_t stencil) {
    if (aspects & DEPTH) c.depth = depth;
    if (aspects & STENCIL) c.stencil = stencil;
    c.known |= aspects;
    if (pass) { pass->valid |= aspects; pass->light |= aspects; }
    if (!pass || !pass->full) c.memory &= uint8_t(~aspects);
}

/* load_none: the device can leave an attachment untouched (VK_KHR_load_store_op_none). */
inline Ops begin(Contents& c, Pass& pass, bool full, bool load_none) {
    pass = Pass{};
    pass.full = full;
    Ops ops{{Load::Load, Load::Load}, full ? Store::Store : Store::None};
    for (int i = 0; i < 2; ++i) {
        uint8_t aspect = uint8_t(1 << i);
        if (full) ops.load[i] = c.known & aspect ? Load::Clear : Load::Load;
        else if (load_none) ops.load[i] = Load::None;
        else if (c.known & aspect) { ops.load[i] = Load::DontCare; c.memory &= uint8_t(~aspect); }
        if (full || ops.load[i] == Load::Load) pass.valid |= aspect;
        if (!full && ops.load[i] == Load::Load) pass.light |= aspect;
        if (full && !load_none && !(c.known & aspect)) pass.light |= aspect;
    }
    return ops;
}

/* D3D11_COMPARISON_LESS_EQUAL or ALWAYS against a depth of 1 rejects nothing: the test needs no contents. */
inline bool depth_passes(const Contents& c, uint32_t func) { return func == 8 || (func == 4 && (c.known & DEPTH) && c.depth == 1.0f); }

/* Before a draw that tests `tests` and writes `writes`: false when the pass has to restart full first. */
inline bool draw(Contents& c, Pass& pass, uint8_t tests, uint8_t writes) {
    if (writes || (tests & ~pass.light)) pass.needed = true;
    if ((writes && !pass.full) || ((tests | writes) & ~pass.valid)) return false;
    c.known &= uint8_t(~writes);
    return true;
}

inline void end(Contents& c, const Pass& pass) { if (pass.full) c.memory = BOTH; }
}  // namespace rdvk::depth_lean
