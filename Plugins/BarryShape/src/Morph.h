// Morph.h
// Pure maths for morphing one closed polygon into another. No OpenFX types.
//
// How it works:
//   1. Every corner becomes an "arc" of the same number of sample points (a sharp corner is
//      the same point repeated). So a corner with radius 0 can grow into a rounded one.
//   2. The shape with fewer corners gets extra corners on its longest edges until both match.
//   3. We try every start corner and both directions, and keep the pairing where the
//      corners are closest. So corners land on corners.
//   4. Each pair of sample points is blended by t (0 = shape A, 1 = shape B).
// The result is a ready-to-use outline: the corners are already rounded. Do NOT round it again.
#pragma once
#include <vector>
#include <cmath>
#include <cstddef>
#include <algorithm>

namespace morph {

struct ArcInfo {
    bool   sharp;           // true = no arc, the corner stays a point
    double ccx, ccy, r;     // arc centre and radius actually used
    double a1, da;          // start angle and signed sweep
    int    need;            // samples needed to stay within about 0.1 unit of a true curve
};

// Geometry of the arc that rounds the corner `cur` (same rules as Rounding.h).
template <class P>
static ArcInfo arcInfo(const P &prev, const P &cur, const P &next, double rad)
{
    const double kPi = 3.14159265358979323846;
    ArcInfo a = { true, 0, 0, 0, 0, 0, 0 };
    if (rad <= 0.0)
        return a;

    double d1x = prev.x - cur.x, d1y = prev.y - cur.y;
    double d2x = next.x - cur.x, d2y = next.y - cur.y;
    double len1 = std::sqrt(d1x * d1x + d1y * d1y);
    double len2 = std::sqrt(d2x * d2x + d2y * d2y);
    if (len1 < 1e-9 || len2 < 1e-9)
        return a;
    d1x /= len1; d1y /= len1;
    d2x /= len2; d2y /= len2;

    double cosT = std::max(-1.0, std::min(1.0, d1x * d2x + d1y * d2y));
    double theta = std::acos(cosT);
    if (theta < 1e-3 || theta > kPi - 1e-3)
        return a;

    double tanHalf = std::tan(theta * 0.5);
    double t = rad / tanHalf;
    double tMax = 0.5 * std::min(len1, len2);
    if (t > tMax) t = tMax;
    double r = t * tanHalf;

    double bx = d1x + d2x, by = d1y + d2y;
    double bl = std::sqrt(bx * bx + by * by);
    bx /= bl; by /= bl;
    double cdist = r / std::sin(theta * 0.5);
    a.ccx = cur.x + bx * cdist;
    a.ccy = cur.y + by * cdist;
    a.r = r;

    double a1 = std::atan2(cur.y + d1y * t - a.ccy, cur.x + d1x * t - a.ccx);
    double a2 = std::atan2(cur.y + d2y * t - a.ccy, cur.x + d2x * t - a.ccx);
    double da = a2 - a1;
    while (da > kPi)   da -= 2.0 * kPi;
    while (da <= -kPi) da += 2.0 * kPi;
    a.a1 = a1;
    a.da = da;

    double stepAng = (r > 0.2) ? 2.0 * std::acos(1.0 - 0.1 / r) : kPi;
    int need = (int) std::ceil(std::fabs(da) / stepAng);
    a.need = std::max(4, std::min(64, need));
    a.sharp = false;
    return a;
}

// One corner of a shape: its position and S+1 sample points along its arc.
template <class P>
struct Vertex {
    P pos;
    std::vector<P> s;
};

// The biggest sample count any corner of either shape needs (at least 4).
template <class P>
static int sampleCount(const std::vector<P> &pts, const std::vector<double> &rad)
{
    const size_t n = pts.size();
    int best = 4;
    for (size_t i = 0; i < n; ++i) {
        ArcInfo a = arcInfo(pts[(i + n - 1) % n], pts[i], pts[(i + 1) % n], rad[i]);
        if (!a.sharp) best = std::max(best, a.need);
    }
    return best;
}

template <class P>
static void buildVertices(const std::vector<P> &pts, const std::vector<double> &rad, int S,
                          std::vector<Vertex<P> > &out)
{
    const size_t n = pts.size();
    out.clear();
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        const P &cur = pts[i];
        ArcInfo a = arcInfo(pts[(i + n - 1) % n], cur, pts[(i + 1) % n], rad[i]);
        Vertex<P> v;
        v.pos = cur;
        v.s.assign((size_t) S + 1, cur);
        if (!a.sharp) {
            for (int k = 0; k <= S; ++k) {
                double ang = a.a1 + a.da * (double) k / (double) S;
                v.s[(size_t) k] = P{ a.ccx + a.r * std::cos(ang), a.ccy + a.r * std::sin(ang) };
            }
        }
        out.push_back(v);
    }
}

template <class P>
static double dist2(const P &a, const P &b)
{
    double dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy;
}

// Add corners to the shape (on its longest edges) until it has n corners.
// A new corner sits in the middle of the straight piece between two arcs, with no rounding of its own.
template <class P>
static void padVertices(std::vector<Vertex<P> > &v, size_t n, int S)
{
    while (v.size() < n) {
        size_t m = v.size();
        size_t bestI = 0;
        double bestLen = -1.0;
        for (size_t i = 0; i < m; ++i) {
            double len = dist2(v[i].s.back(), v[(i + 1) % m].s.front());
            if (len > bestLen) { bestLen = len; bestI = i; }
        }
        const P &e0 = v[bestI].s.back();
        const P &e1 = v[(bestI + 1) % m].s.front();
        P mid = P{ 0.5 * (e0.x + e1.x), 0.5 * (e0.y + e1.y) };
        Vertex<P> nv;
        nv.pos = mid;
        nv.s.assign((size_t) S + 1, mid);
        v.insert(v.begin() + (std::ptrdiff_t) (bestI + 1), nv);
    }
}

// The same corners walked the other way round (each arc walked backwards too).
template <class P>
static std::vector<Vertex<P> > reversedVertices(const std::vector<Vertex<P> > &v)
{
    std::vector<Vertex<P> > r(v.rbegin(), v.rend());
    for (Vertex<P> &x : r)
        std::reverse(x.s.begin(), x.s.end());
    return r;
}

// Morph outline between shape A and shape B at t (0 = A, 1 = B).
//   pa, pb : the corner points of each shape (any number, at least 3)
//   ra, rb : corner radius of each point, in the same units as the points (0 = sharp). Same length as the points.
//   flip   : false = the closest pairing. true = the best pairing in the OTHER direction (use it if a morph twists).
// Returns the finished outline (corners already rounded). Returns an empty list if it cannot morph
// (fewer than 3 points, or radius lists of the wrong length): the caller should then use shape A.
template <class P>
static std::vector<P> morphOutline(const std::vector<P> &pa, const std::vector<double> &ra,
                                   const std::vector<P> &pb, const std::vector<double> &rb, double t,
                                   bool flip = false)
{
    std::vector<P> out;
    if (pa.size() < 3 || pb.size() < 3 || ra.size() != pa.size() || rb.size() != pb.size())
        return out;
    t = std::max(0.0, std::min(1.0, t));

    const int S = std::max(sampleCount(pa, ra), sampleCount(pb, rb));
    std::vector<Vertex<P> > va, vb;
    buildVertices(pa, ra, S, va);
    buildVertices(pb, rb, S, vb);

    const size_t n = std::max(va.size(), vb.size());
    padVertices(va, n, S);
    padVertices(vb, n, S);

    // Pairing: try both directions and every start corner. Per direction, keep the start with the closest corners.
    std::vector<Vertex<P> > vr = reversedVertices(vb);
    const std::vector<Vertex<P> > *lists[2] = { &vb, &vr };
    double listCost[2] = { 1e300, 1e300 };
    size_t listShift[2] = { 0, 0 };
    for (int li = 0; li < 2; ++li) {
        const std::vector<Vertex<P> > &L = *lists[li];
        for (size_t shift = 0; shift < n; ++shift) {
            double cost = 0.0;
            for (size_t i = 0; i < n; ++i)
                cost += dist2(va[i].pos, L[(i + shift) % n].pos);
            if (cost < listCost[li] - 1e-12) { listCost[li] = cost; listShift[li] = shift; }
        }
    }
    int bestList = (listCost[1] < listCost[0] - 1e-12) ? 1 : 0;   // closest direction
    if (flip) bestList = 1 - bestList;                             // the other one
    const size_t bestShift = listShift[bestList];
    const std::vector<Vertex<P> > &B = *lists[bestList];

    // Blend every sample pair, dropping points that repeat the one before.
    out.reserve(n * (size_t) (S + 1));
    for (size_t i = 0; i < n; ++i) {
        const Vertex<P> &a = va[i];
        const Vertex<P> &b = B[(i + bestShift) % n];
        for (int k = 0; k <= S; ++k) {
            const P &pa0 = a.s[(size_t) k];
            const P &pb0 = b.s[(size_t) k];
            P p = P{ (1.0 - t) * pa0.x + t * pb0.x, (1.0 - t) * pa0.y + t * pb0.y };
            if (!out.empty() && dist2(out.back(), p) < 1e-12)
                continue;
            out.push_back(p);
        }
    }
    while (out.size() > 1 && dist2(out.back(), out.front()) < 1e-12)
        out.pop_back();
    if (out.size() < 3)
        out.clear();
    return out;
}

} // namespace morph
