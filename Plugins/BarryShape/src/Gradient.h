// Gradient.h
// Pure maths for a linear gradient across a shape. No OpenFX types.
#pragma once
#include <vector>
#include <cmath>
#include <algorithm>

// The gradient runs along a direction. t = 0 at the point of the shape farthest "behind" that
// direction, t = 1 at the point farthest "ahead". So it always fits the shape exactly,
// and it follows the shape when it moves, scales or rotates.
struct LinearGrad {
    double dx, dy;      // unit direction (angle 0 = left to right, 90 = bottom to top, y up)
    double minProj;     // smallest position along the direction over the shape's points
    double invRange;    // 1 / (largest - smallest), 0 if the shape has no extent that way
};

template <class P>
static void prepareLinear(const std::vector<P> &pts, double angleDeg, LinearGrad &g)
{
    const double kPi = 3.14159265358979323846;
    double a = angleDeg * kPi / 180.0;
    g.dx = std::cos(a);
    g.dy = std::sin(a);
    g.minProj = 0.0;
    g.invRange = 0.0;
    if (pts.empty())
        return;
    double lo = 1e300, hi = -1e300;
    for (const P &p : pts) {
        double d = p.x * g.dx + p.y * g.dy;
        lo = std::min(lo, d);
        hi = std::max(hi, d);
    }
    g.minProj = lo;
    double range = hi - lo;
    g.invRange = (range > 1e-9) ? 1.0 / range : 0.0;
}

// Position 0..1 along the gradient for the point (px, py).
static inline float linearT(const LinearGrad &g, double px, double py)
{
    double t = (px * g.dx + py * g.dy - g.minProj) * g.invRange;
    return (float) std::max(0.0, std::min(1.0, t));
}

// out = c0 at t = 0, c1 at t = 1 (straight RGB, 3 floats).
static inline void mixColor(const float *c0, const float *c1, float t, float *out)
{
    for (int i = 0; i < 3; ++i)
        out[i] = c0[i] + (c1[i] - c0[i]) * t;
}

// ---------------------------------------------------------------------------
// Other gradient shapes. All of them fit the shape, so they follow it when it moves, scales or rotates.
//   Radial  : colour 0 at the centre of the shape, colour 1 at its farthest point.
//   Angular : colour 0 to colour 1 once round the centre, starting at the angle (a hard seam there).
//   Diamond : like radial, but the lines of equal colour are diamonds, turned by the angle.
// The centre is the middle of the shape's bounding box.
// ---------------------------------------------------------------------------
enum GradKind { kGradRadial = 1, kGradAngular = 2, kGradDiamond = 3 };

struct Grad {
    int    kind = kGradRadial;
    double cx = 0.0, cy = 0.0;      // centre
    double ux = 1.0, uy = 0.0;      // unit direction of the angle
    double invRadius = 0.0;         // radial: 1 / farthest distance
    double invHu = 0.0, invHv = 0.0;// diamond: 1 / half extent along and across the angle
    double invMetric = 0.0;         // diamond: 1 / largest diamond distance of any point
    double startAngle = 0.0;        // angular: radians
};

template <class P>
static void prepareGrad(int kind, const std::vector<P> &pts, double angleDeg, Grad &g)
{
    const double kPi = 3.14159265358979323846;
    g = Grad();
    g.kind = kind;
    double a = angleDeg * kPi / 180.0;
    g.ux = std::cos(a);
    g.uy = std::sin(a);
    g.startAngle = a;
    if (pts.empty())
        return;

    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    for (const P &p : pts) {
        x0 = std::min(x0, (double) p.x); x1 = std::max(x1, (double) p.x);
        y0 = std::min(y0, (double) p.y); y1 = std::max(y1, (double) p.y);
    }
    g.cx = 0.5 * (x0 + x1);
    g.cy = 0.5 * (y0 + y1);

    double maxD = 0.0, hu = 0.0, hv = 0.0;
    for (const P &p : pts) {
        double dx = p.x - g.cx, dy = p.y - g.cy;
        maxD = std::max(maxD, std::sqrt(dx * dx + dy * dy));
        double u = dx * g.ux + dy * g.uy;
        double v = -dx * g.uy + dy * g.ux;
        hu = std::max(hu, std::fabs(u));
        hv = std::max(hv, std::fabs(v));
    }
    g.invRadius = (maxD > 1e-9) ? 1.0 / maxD : 0.0;
    g.invHu = (hu > 1e-9) ? 1.0 / hu : 0.0;
    g.invHv = (hv > 1e-9) ? 1.0 / hv : 0.0;

    double maxM = 0.0;
    for (const P &p : pts) {
        double dx = p.x - g.cx, dy = p.y - g.cy;
        double u = dx * g.ux + dy * g.uy;
        double v = -dx * g.uy + dy * g.ux;
        maxM = std::max(maxM, std::fabs(u) * g.invHu + std::fabs(v) * g.invHv);
    }
    g.invMetric = (maxM > 1e-9) ? 1.0 / maxM : 0.0;
}

// Position 0..1 along the gradient for the point (px, py).
static inline float gradT(const Grad &g, double px, double py)
{
    const double kPi = 3.14159265358979323846;
    double dx = px - g.cx, dy = py - g.cy;
    double t = 0.0;
    if (g.kind == kGradRadial) {
        t = std::sqrt(dx * dx + dy * dy) * g.invRadius;
    } else if (g.kind == kGradAngular) {
        if (dx != 0.0 || dy != 0.0) {
            double a = std::atan2(dy, dx) - g.startAngle;
            a = a / (2.0 * kPi);
            t = a - std::floor(a);              // 0 at the start angle, growing counter-clockwise
        }
    } else {
        double u = dx * g.ux + dy * g.uy;
        double v = -dx * g.uy + dy * g.ux;
        t = (std::fabs(u) * g.invHu + std::fabs(v) * g.invHv) * g.invMetric;
    }
    return (float) std::max(0.0, std::min(1.0, t));
}
