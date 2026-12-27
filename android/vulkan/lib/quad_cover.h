/* Passes whose first draw overwrites the whole target do not need its old contents.
 *
 * D3D11 cannot say so (the game never calls DiscardView), so every pass of the interface's glass blur loaded the target
 * it then overwrote: about 140 half-size RGBA16F passes a frame on the HUD of a late city, 1.3 MB each, read back into
 * tile memory for nothing.  Context::quad_points and covers() prove it per draw: no blending, all channels written, no scissor,
 * depth test, culling or discard, a viewport of the whole target, and two triangles that cover it, checked here from the
 * vertices, indices and transform the CPU wrote.
 *
 * The shaders are named by shaderlib::fnv1a64 of their DXBC; tests/test_rdvk_quad_cover.py checks the listed properties
 * against the packaged shader library. */
#pragma once
#include <cstdint>

namespace rdvk::quad_cover {
/* Position = (v0.x, v0.y, 0, 1). */
constexpr uint64_t VS_DIRECT = 0xfd21721d2010768cull;
/* Position = v0.x * cb2[0] + v0.y * cb2[1] + v0.z * cb2[2] + cb2[3]. */
constexpr uint64_t VS_MATRIX = 0x4b5fd6586ce0fb4dull;
/* Gaussian blur and plain copy: every path writes all of o0, no discard. */
constexpr uint64_t PS_BLUR = 0xc2406ff6d1fef0beull;
constexpr uint64_t PS_COPY = 0x2cdea53796fd1763ull;

struct Point { float x, y; };

inline bool transform(const float v[3], const float m[16], Point& out) {
    float r[4];
    for (int i = 0; i < 4; ++i) r[i] = v[1] * m[4 + i] + v[0] * m[i] + v[2] * m[8 + i] + m[12 + i];
    out = Point{r[0], r[1]};
    return r[3] == 1.0f && r[2] >= 0.0f && r[2] <= 1.0f;   /* no perspective, not clipped by depth */
}

/* Two triangles, clip-space positions with w = 1: together one rectangle that contains the whole viewport.  The shared
 * diagonal has bitwise equal ends, so no pixel falls between them. */
inline bool covers(const Point (&p)[6]) {
    float x0 = p[0].x, x1 = x0, y0 = p[0].y, y1 = y0;
    for (const Point& q : p) {
        if (!(q.x >= -16.0f && q.x <= 16.0f && q.y >= -16.0f && q.y <= 16.0f)) return false;   /* also NaN */
        x0 = q.x < x0 ? q.x : x0; x1 = q.x > x1 ? q.x : x1;
        y0 = q.y < y0 ? q.y : y0; y1 = q.y > y1 ? q.y : y1;
    }
    const float edge = 1.0f - 1e-5f;   /* a pixel centre is at least 1/16384 inside of the edge */
    if (x0 > -edge || x1 < edge || y0 > -edge || y1 < edge) return false;
    unsigned seen[2] = {0, 0};
    for (int i = 0; i < 6; ++i) {
        if ((p[i].x != x0 && p[i].x != x1) || (p[i].y != y0 && p[i].y != y1)) return false;
        seen[i / 3] |= 1u << ((p[i].x == x1 ? 1u : 0u) | (p[i].y == y1 ? 2u : 0u));
    }
    /* Each triangle has three corners; the corners they miss are opposite ones: 0-3 or 1-2. */
    const unsigned a = 15u ^ seen[0], b = 15u ^ seen[1];
    return (a == 1 && b == 8) || (a == 8 && b == 1) || (a == 2 && b == 4) || (a == 4 && b == 2);
}

}  // namespace rdvk::quad_cover
