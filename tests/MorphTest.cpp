// MorphTest.cpp
// Standalone check of Morph.h. No OpenFX, no Resolve.
// Compile in the x64 Native Tools prompt:
//   cd /d D:\DavinciCoding\OpenfxProject\MyFirstPlugin\tests
//   cl /EHsc /std:c++17 MorphTest.cpp /Fe:MorphTest.exe
#include <cstdio>
#include <cmath>
#include <vector>
#include <random>
#include <algorithm>
#include "../src/Rounding.h"
#include "../src/Morph.h"

struct Pt { double x, y; };

static int gFails = 0, gChecks = 0;
static void check(const char *name, bool ok)
{
    ++gChecks;
    if (!ok) { ++gFails; printf("FAIL %s\n", name); }
}

// Distance from p to the closed polyline.
static double distToPoly(const std::vector<Pt> &poly, const Pt &p)
{
    double best = 1e300;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const Pt &a = poly[i], &b = poly[(i + 1) % n];
        double dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
        double t = (l2 > 0) ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2 : 0;
        t = std::max(0.0, std::min(1.0, t));
        double cx = a.x + t * dx - p.x, cy = a.y + t * dy - p.y;
        best = std::min(best, std::sqrt(cx * cx + cy * cy));
    }
    return best;
}

// Biggest gap between two closed polylines (both directions).
static double hausdorff(const std::vector<Pt> &a, const std::vector<Pt> &b)
{
    double m = 0;
    for (const Pt &p : a) m = std::max(m, distToPoly(b, p));
    for (const Pt &p : b) m = std::max(m, distToPoly(a, p));
    return m;
}

static bool finite(const std::vector<Pt> &v)
{
    for (const Pt &p : v)
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
    return true;
}

// Reference: the plugin's existing corner rounding (each radius given as an absolute value).
static std::vector<Pt> rounded(const std::vector<Pt> &pts, const std::vector<double> &rad)
{
    return roundCorners(pts, 100.0, &rad);
}

static std::vector<Pt> rectPts(double x0, double y0, double x1, double y1)
{
    return { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } };
}

static std::vector<Pt> starPts(double cx, double cy, double R, double r)
{
    std::vector<Pt> v;
    for (int i = 0; i < 10; ++i) {
        double rr = (i % 2 == 0) ? R : r;
        double a = 3.14159265358979 * (0.5 + i / 5.0);
        v.push_back({ cx + rr * std::cos(a), cy + rr * std::sin(a) });
    }
    return v;
}

static std::vector<double> all(size_t n, double r) { return std::vector<double>(n, r); }

int main()
{
    const double kTol = 0.35;   // two polylines of the same arcs stay within this

    // ---- t = 0 is shape A (rounded), t = 1 is shape B (rounded) ----
    {
        auto A = rectPts(200, 200, 700, 600);
        auto B = starPts(960, 540, 300, 120);
        auto ra = all(4, 60), rb = all(10, 15);
        auto m0 = morph::morphOutline(A, ra, B, rb, 0.0);
        auto m1 = morph::morphOutline(A, ra, B, rb, 1.0);
        check("rect->star: t0 not empty", m0.size() >= 3);
        check("rect->star: t1 not empty", m1.size() >= 3);
        check("rect->star: t0 equals rounded A", hausdorff(m0, rounded(A, ra)) < kTol);
        check("rect->star: t1 equals rounded B", hausdorff(m1, rounded(B, rb)) < kTol);
        auto mh = morph::morphOutline(A, ra, B, rb, 0.5);
        check("rect->star: t0.5 finite", mh.size() >= 3 && finite(mh));
    }

    // ---- 3 corners to 4 corners ----
    {
        std::vector<Pt> A = { { 300, 200 }, { 800, 200 }, { 550, 700 } };
        auto B = rectPts(900, 300, 1400, 800);
        auto ra = all(3, 0), rb = all(4, 0);
        auto m0 = morph::morphOutline(A, ra, B, rb, 0.0);
        auto m1 = morph::morphOutline(A, ra, B, rb, 1.0);
        check("tri->rect: t0 equals A", hausdorff(m0, A) < 1e-6);
        check("tri->rect: t1 equals B", hausdorff(m1, B) < 1e-6);
    }

    // ---- the same shape, listed from a different start corner or the other way round ----
    {
        auto A = rectPts(200, 200, 700, 600);
        auto ra = all(4, 0);
        for (int shift = 1; shift < 4; ++shift) {
            std::vector<Pt> B;
            for (int i = 0; i < 4; ++i) B.push_back(A[(i + shift) % 4]);
            auto m = morph::morphOutline(A, ra, B, ra, 0.5);
            check("same shape, shifted start: t0.5 equals A", hausdorff(m, A) < 1e-6);
        }
        std::vector<Pt> R(A.rbegin(), A.rend());
        auto m = morph::morphOutline(A, ra, R, ra, 0.5);
        check("same shape, reversed winding: t0.5 equals A", hausdorff(m, A) < 1e-6);
    }

    // ---- two squares: halfway is the square halfway between them ----
    {
        auto A = rectPts(200, 200, 600, 600);
        auto B = rectPts(100, 100, 700, 700);
        auto m = morph::morphOutline(A, all(4, 0), B, all(4, 0), 0.5);
        check("square->bigger square: t0.5", hausdorff(m, rectPts(150, 150, 650, 650)) < 1e-6);
    }

    // ---- a sharp corner grows into a rounded one ----
    {
        auto A = rectPts(200, 200, 700, 600);
        auto mHalf = morph::morphOutline(A, all(4, 0), A, all(4, 100), 0.5);
        auto mFull = morph::morphOutline(A, all(4, 0), A, all(4, 100), 1.0);
        Pt corner = { 200, 200 };
        double dHalf = distToPoly(mHalf, corner), dFull = distToPoly(mFull, corner);
        check("sharp->round: halfway cuts the corner", dHalf > 1.0);
        check("sharp->round: full cuts it more", dFull > dHalf);
    }

    // ---- rectangle with a big radius is a circle, and a circle morphs to a star without breaking ----
    {
        auto A = rectPts(660, 290, 1260, 890);               // 600 x 600
        auto B = starPts(960, 540, 300, 120);
        auto m = morph::morphOutline(A, all(4, 300), B, all(10, 0), 0.5);
        check("circle->star: t0.5 finite", m.size() >= 3 && finite(m));
        auto m0 = morph::morphOutline(A, all(4, 300), B, all(10, 0), 0.0);
        check("circle->star: t0 is the circle", hausdorff(m0, rounded(A, all(4, 300))) < kTol);
    }

    // ---- Flip direction: the other pairing, so the result is different ----
    {
        std::vector<Pt> A = { { 300, 200 }, { 800, 200 }, { 550, 700 } };
        std::vector<Pt> B = { { 1000, 300 }, { 1600, 350 }, { 1200, 900 } };
        auto plain = morph::morphOutline(A, all(3, 0), B, all(3, 0), 0.5, false);
        auto flipped = morph::morphOutline(A, all(3, 0), B, all(3, 0), 0.5, true);
        std::vector<Pt> half = { { 650, 250 }, { 1200, 275 }, { 875, 800 } };   // the straight blend
        check("flip: normal pairing is the straight blend", hausdorff(plain, half) < 1e-6);
        check("flip: flipped pairing still gives a shape", flipped.size() >= 3);
        check("flip: flipped pairing is different", hausdorff(flipped, half) > 20.0);
        auto f0 = morph::morphOutline(A, all(3, 0), B, all(3, 0), 0.0, true);
        check("flip: t0 still equals A", hausdorff(f0, A) < 1e-6);
        auto f1 = morph::morphOutline(A, all(3, 0), B, all(3, 0), 1.0, true);
        check("flip: t1 still equals B", hausdorff(f1, B) < 1e-6);
    }

    // ---- bad input returns empty ----
    {
        std::vector<Pt> two = { { 0, 0 }, { 1, 1 } };
        auto B = rectPts(0, 0, 10, 10);
        check("bad input: 2 points", morph::morphOutline(two, all(2, 0), B, all(4, 0), 0.5).empty());
        check("bad input: wrong radius list", morph::morphOutline(B, all(3, 0), B, all(4, 0), 0.5).empty());
    }

    // ---- fuzz: random shapes, random radii, random t ----
    {
        std::mt19937 rng(777);
        auto rnd = [&](double lo, double hi) { return std::uniform_real_distribution<double>(lo, hi)(rng); };
        int bad = 0;
        for (int trial = 0; trial < 400; ++trial) {
            int na = 3 + (int) (rng() % 14), nb = 3 + (int) (rng() % 14);
            std::vector<Pt> A, B;
            std::vector<double> ra, rb;
            for (int i = 0; i < na; ++i) { A.push_back({ rnd(0, 1920), rnd(0, 1080) }); ra.push_back((rng() % 3 == 0) ? 0.0 : rnd(0, 120)); }
            for (int i = 0; i < nb; ++i) { B.push_back({ rnd(0, 1920), rnd(0, 1080) }); rb.push_back((rng() % 3 == 0) ? 0.0 : rnd(0, 120)); }
            double t = rnd(0, 1);
            auto m = morph::morphOutline(A, ra, B, rb, t);
            bool ok = m.size() >= 3 && finite(m);
            for (const Pt &p : m)
                if (p.x < -1 || p.x > 1921 || p.y < -1 || p.y > 1081) ok = false;
            auto m0 = morph::morphOutline(A, ra, B, rb, 0.0);
            auto m1 = morph::morphOutline(A, ra, B, rb, 1.0);
            if (m0.size() < 3 || m1.size() < 3) ok = false;
            else {
                if (hausdorff(m0, rounded(A, ra)) > kTol) ok = false;
                if (hausdorff(m1, rounded(B, rb)) > kTol) ok = false;
            }
            if (!ok) { ++bad; if (bad < 5) printf("fuzz trial %d na %d nb %d t %.3f\n", trial, na, nb, t); }
        }
        check("fuzz: 400 random morphs, t0 and t1 match the rounded shapes", bad == 0);
    }

    printf("%d checks, %d failures\n", gChecks, gFails);
    printf(gFails == 0 ? "ALL PASSED\n" : "SOME FAILED\n");
    return gFails == 0 ? 0 : 1;
}
