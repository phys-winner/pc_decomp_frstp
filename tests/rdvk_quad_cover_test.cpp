/* Host test of android/vulkan/lib/quad_cover.h: a quad it accepts covers every pixel centre of the target. */
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <random>
#include "quad_cover.h"
using namespace rdvk::quad_cover;

static double edge(Point a, Point b, double x, double y) { return (double(b.x) - a.x) * (y - a.y) - (double(b.y) - a.y) * (x - a.x); }
static bool inside(const Point* t, double x, double y) {   /* edges count as inside: the shared one is covered by a triangle either way */
    double a = edge(t[0], t[1], x, y), b = edge(t[1], t[2], x, y), c = edge(t[2], t[0], x, y);
    double area = edge(t[0], t[1], t[2].x, t[2].y);
    return area != 0 && ((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0));
}
static bool all_pixels(const Point (&p)[6], int w, int h) {
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        double cx = (x + 0.5) / w * 2 - 1, cy = (y + 0.5) / h * 2 - 1;
        if (!inside(p, cx, cy) && !inside(p + 3, cx, cy)) return false;
    }
    return true;
}
#define CHECK(x) do { if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    const Point c[4] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
    auto quad = [&](int a, int b, int d, int e, int f, int g) { Point p[6] = {c[a], c[b], c[d], c[e], c[f], c[g]}; return covers(p); };
    CHECK(quad(0, 1, 2, 2, 1, 3)); CHECK(quad(0, 1, 3, 0, 3, 2)); CHECK(quad(2, 0, 1, 1, 3, 2));
    CHECK(!quad(0, 1, 2, 0, 1, 2)); CHECK(!quad(0, 1, 2, 0, 1, 3)); CHECK(!quad(0, 0, 1, 2, 1, 3)); CHECK(!quad(0, 1, 2, 3, 3, 3));
    Point nan[6] = {c[0], c[1], c[2], c[2], c[1], c[3]}; nan[4].x = std::nanf(""); CHECK(!covers(nan));
    std::mt19937 rng(7);
    unsigned accepted = 0, rejected = 0, covering = 0;
    const float values[] = {-1.0f, 1.0f, -1.5f, 1.25f, -0.99f, 0.99f, 0.0f, -0.999999f, 0.999999f};
    for (int n = 0; n < 400000; ++n) {
        Point p[6];
        if (n % 3 == 2) {   /* two triangles of one rectangle, each without one corner */
            const float lo[] = {-1.0f, -1.5f, -0.999999f, -0.99f}, hi[] = {1.0f, 1.25f, 0.999999f, 0.99f};
            float x[2] = {lo[rng() % 4], hi[rng() % 4]}, y[2] = {lo[rng() % 4], hi[rng() % 4]};
            for (int t = 0; t < 2; ++t) {
                const int missing = rng() & 3, shift = rng() % 3;
                for (int k = 0; k < 3; ++k) { const int corner = (missing + 1 + (k + shift) % 3) & 3; p[t * 3 + k] = {x[corner & 1], y[corner >> 1]}; }
            }
        } else if (n % 3) {   /* corners of one rectangle in any order */
            float x[2] = {values[rng() % 9], values[rng() % 9]}, y[2] = {values[rng() % 9], values[rng() % 9]};
            for (Point& q : p) q = {x[rng() & 1], y[rng() & 1]};
        } else for (Point& q : p) q = {values[rng() % 9], values[rng() % 9]};
        const int w = 3 + int(rng() % 9), h = 3 + int(rng() % 9);
        const bool full = all_pixels(p, w, h);
        covering += full;
        if (covers(p)) { ++accepted; if (!full) { std::printf("accepted a quad with a hole\n"); return 1; } } else ++rejected;
    }
    CHECK(accepted > 1000);
    const float unit[16] = {2, 0, 0, 0, 0, -2, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1};
    const float v[4][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}}; const int order[6] = {0, 1, 2, 2, 1, 3};
    Point p[6];
    for (int i = 0; i < 6; ++i) CHECK(transform(v[order[i]], unit, p[i]));
    CHECK(covers(p));
    float moved[16]; for (int i = 0; i < 16; ++i) moved[i] = unit[i];
    moved[12] = -0.9f; for (int i = 0; i < 6; ++i) CHECK(transform(v[order[i]], moved, p[i])); CHECK(!covers(p));
    moved[15] = 2; CHECK(!transform(v[0], moved, p[0])); moved[15] = 1; moved[14] = -0.1f; CHECK(!transform(v[0], moved, p[0]));
    std::printf("RDVK_QUAD_COVER accepted=%u rejected=%u covering=%u PASS\n", accepted, rejected, covering);
}
