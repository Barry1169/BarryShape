// RoundingTest.cpp
// Standalone check of roundCorners in Rounding.h (roundCornersSmooth is
// covered by SmoothingTest.cpp). No OpenFX, no Resolve.
// NOTE: the original test file was committed as all zero bytes and had to be
// rewritten from the header's documented behaviour. Build via CMake/CTest.
#include <cstdio>
#include <cmath>
#include <vector>
#include "Rounding.h"

struct Pt { double x, y; };

static int gFails = 0, gChecks = 0;
static void check(const char *name, bool ok)
{
    ++gChecks;
    if (!ok) { ++gFails; printf("FAIL %s\n", name); }
}
static double dist(const Pt &a, const Pt &b)
{
    double dx = a.x - b.x, dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}
static bool samePoly(const std::vector<Pt> &a, const std::vector<Pt> &b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].x != b[i].x || a[i].y != b[i].y) return false;
    return true;
}
static bool allFinite(const std::vector<Pt> &p)
{
    for (const Pt &q : p)
        if (!std::isfinite(q.x) || !std::isfinite(q.y)) return false;
    return true;
}

int main()
{
    const std::vector<Pt> sq = { {0,0}, {100,0}, {100,100}, {0,100} };

    // radius 0 and tiny inputs: unchanged.
    check("radius 0 returns input", samePoly(roundCorners(sq, 0.0), sq));
    const std::vector<Pt> two = { {0,0}, {10,10} };
    check("fewer than 3 points returns input", samePoly(roundCorners(two, 5.0), two));

    // A rounded square: more points, corners cut, still inside the 0..100 box.
    const std::vector<Pt> r = roundCorners(sq, 10.0);
    check("rounded square has more points", r.size() > sq.size());
    check("rounded square finite", allFinite(r));
    bool inside = true;
    for (const Pt &p : r)
        if (p.x < -1e-9 || p.x > 100.0 + 1e-9 || p.y < -1e-9 || p.y > 100.0 + 1e-9) inside = false;
    check("rounded square stays in its box", inside);
    double nearestToCorner = 1e300;
    for (const Pt &p : r) nearestToCorner = std::min(nearestToCorner, dist(p, Pt{0,0}));
    check("corner itself is cut off", nearestToCorner > 1.0);
    bool touchesEdges = false;   // the straight bottom edge survives between the arcs
    for (const Pt &p : r) {
        // Arc endpoints are calculated with sin/cos. Allow a few floating-point
        // ulps instead of requiring an exact zero on different compilers.
        if (std::fabs(p.y) <= 1e-9 && p.x > 1e-9 && p.x < 100.0 - 1e-9)
            touchesEdges = true;
    }
    check("touch points stay on the bottom edge", touchesEdges);

    // Oversized radius is clamped to half an edge, never NaN / outside the box.
    const std::vector<Pt> big = roundCorners(sq, 100000.0);
    check("huge radius finite", allFinite(big));
    bool bigInside = true;
    for (const Pt &p : big)
        if (p.x < -1e-9 || p.x > 100.0 + 1e-9 || p.y < -1e-9 || p.y > 100.0 + 1e-9) bigInside = false;
    check("huge radius clamped inside box", bigInside);

    // Per-corner multipliers: wrong length is ignored...
    const std::vector<double> wrongSize = { 50.0, 50.0 };
    check("wrong-size mult ignored", samePoly(roundCorners(sq, 10.0, &wrongSize), r));

    // ...all-100 multipliers equal the plain call...
    const std::vector<double> all100 = { 100.0, 100.0, 100.0, 100.0 };
    check("mult 100 = plain radius", samePoly(roundCorners(sq, 10.0, &all100), r));

    // ...and a 0 multiplier keeps that corner sharp (the corner point survives).
    const std::vector<double> sharpFirst = { 0.0, 100.0, 100.0, 100.0 };
    const std::vector<Pt> sharp = roundCorners(sq, 10.0, &sharpFirst);
    bool hasCorner = false;
    for (const Pt &p : sharp)
        if (p.x == sq[0].x && p.y == sq[0].y) hasCorner = true;
    check("mult 0 keeps corner sharp", hasCorner);

    // Duplicate consecutive points (zero-length edge) must not produce NaN.
    const std::vector<Pt> dup = { {0,0}, {100,0}, {100,0}, {100,100}, {0,100} };
    check("duplicate point: finite output", allFinite(roundCorners(dup, 10.0)));

    // Smoothing 0 is exactly the plain arc version.
    check("smooth(0) == roundCorners", samePoly(roundCornersSmooth(sq, 10.0, 0.0), r));

    printf("%d checks, %d failures\n", gChecks, gFails);
    printf(gFails == 0 ? "ALL PASSED\n" : "SOME FAILED\n");
    return gFails == 0 ? 0 : 1;
}
