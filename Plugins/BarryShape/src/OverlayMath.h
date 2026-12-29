// OverlayMath.h
// Pure geometry for viewer interactions. Kept independent of OFX so the
// important Crop behaviour can be tested without Resolve or a graphics host.
#pragma once
#include <cmath>
#include <cstddef>
#include <vector>

// Convert a pen position in viewport pixels to the canonical origin of the
// viewer. The same equation applies while the pointer moves without panning:
// both terms change together, so the resulting origin stays constant.
static inline bool viewOriginFromPen(double penX, double penY,
                                     int viewportX, int viewportY,
                                     double scaleX, double scaleY,
                                     double &originX, double &originY)
{
    if (viewportX < 0 || viewportY < 0 ||
        scaleX <= 0.0 || scaleY <= 0.0 ||
        !std::isfinite(scaleX) || !std::isfinite(scaleY))
        return false;
    const double ox = penX - viewportX * scaleX;
    const double oy = penY - viewportY * scaleY;
    if (!std::isfinite(ox) || !std::isfinite(oy))
        return false;
    originX = ox;
    originY = oy;
    return true;
}

// Extrapolate a viewport origin after a zoom about a known canonical anchor.
// Until the next pen event supplies exact viewport data, this keeps a fixed
// screen-space toolbar anchored instead of letting it drift with the image.
static inline double viewOriginAtScale(double anchor, double oldOrigin,
                                       double oldScale, double newScale)
{
    if (oldScale <= 0.0 || newScale <= 0.0 ||
        !std::isfinite(oldScale) || !std::isfinite(newScale))
        return oldOrigin;
    return anchor - (anchor - oldOrigin) * (newScale / oldScale);
}

// Move one closed-polygon edge along its own normal. Only the two vertices
// belonging to that edge change; all other vertices are copied unchanged.
// For a rectangle's top edge this raises/lowers just the two top vertices,
// leaving the bottom edge and both x coordinates untouched.
template <class P>
static inline bool cropEdgeFromDrag(const std::vector<P> &points, std::size_t edge,
                                    const P &startPen, const P &currentPen,
                                    std::vector<P> &out)
{
    out.clear();
    const std::size_t n = points.size();
    if (n < 2 || edge >= n)
        return false;

    const std::size_t next = (edge + 1) % n;
    const P a = points[edge];
    const P b = points[next];
    const double ex = b.x - a.x;
    const double ey = b.y - a.y;
    const double len = std::sqrt(ex * ex + ey * ey);
    if (len <= 1e-12)
        return false;

    const double nx = -ey / len;
    const double ny = ex / len;
    const double distance = (currentPen.x - startPen.x) * nx
                          + (currentPen.y - startPen.y) * ny;
    out = points;
    out[edge].x += nx * distance;
    out[edge].y += ny * distance;
    out[next].x += nx * distance;
    out[next].y += ny * distance;
    return true;
}

// Inputs and result for the transform-only Resize path. Width/Height change
// the scale; Offset X/Y compensate so the opposite handle stays anchored.
struct ResizeAnchor {
    double oldScaleX = 1.0, oldScaleY = 1.0;
    double newScaleX = 1.0, newScaleY = 1.0;
    double oppositeX = 0.0, oppositeY = 0.0;
    double centerX = 0.0, centerY = 0.0;
    double rotationCos = 1.0, rotationSin = 0.0;
    double frameWidth = 1.0, frameHeight = 1.0;
    double oldOffsetXPct = 0.0, oldOffsetYPct = 0.0;
};

// Inverse of Render/Overlay's scale, rotation, and offset transform.
struct ShapeTransform {
    double offsetX = 0.0, offsetY = 0.0;
    double centerX = 0.0, centerY = 0.0;
    double scaleX = 1.0, scaleY = 1.0;
    double rotationCos = 1.0, rotationSin = 0.0;
};

template <class P>
static inline P displayToShapePoint(const P &display, const ShapeTransform &t)
{
    const double qx = display.x - t.offsetX - t.centerX;
    const double qy = display.y - t.offsetY - t.centerY;
    const double rx = qx * t.rotationCos + qy * t.rotationSin;
    const double ry = -qx * t.rotationSin + qy * t.rotationCos;
    const double sx = t.scaleX != 0.0 ? t.scaleX : 1.0;
    const double sy = t.scaleY != 0.0 ? t.scaleY : 1.0;
    P out = display;
    out.x = t.centerX + rx / sx;
    out.y = t.centerY + ry / sy;
    return out;
}

struct OffsetPercent {
    double x = 0.0, y = 0.0;
};

// Rotation around an arbitrary display-space pivot. Render rotates around the
// frame centre and then applies Offset X/Y, so changing Rotation alone moves a
// non-centred shape. This compensation keeps the chosen pivot fixed while the
// rotation changes, which is the behaviour expected from a transform handle.
struct RotationAnchor {
    double centerX = 0.0, centerY = 0.0;
    double oldOffsetX = 0.0, oldOffsetY = 0.0;       // canonical units
    double pivotX = 0.0, pivotY = 0.0;               // display units
    double deltaCos = 1.0, deltaSin = 0.0;
    double frameWidth = 1.0, frameHeight = 1.0;
    double oldOffsetXPct = 0.0, oldOffsetYPct = 0.0;
};

static inline OffsetPercent compensatedRotationOffset(const RotationAnchor &a)
{
    OffsetPercent out;
    out.x = a.oldOffsetXPct;
    out.y = a.oldOffsetYPct;
    if (a.frameWidth <= 0.0 || a.frameHeight <= 0.0)
        return out;

    // The old rotation's fixed point is frame centre + old offset. Rotate that
    // point around the requested pivot, then solve for the new offset.
    const double oldX = a.centerX + a.oldOffsetX;
    const double oldY = a.centerY + a.oldOffsetY;
    const double vx = oldX - a.pivotX;
    const double vy = oldY - a.pivotY;
    const double rx = vx * a.deltaCos - vy * a.deltaSin;
    const double ry = vx * a.deltaSin + vy * a.deltaCos;
    const double newOffsetX = a.pivotX + rx - a.centerX;
    const double newOffsetY = a.pivotY + ry - a.centerY;
    out.x += (newOffsetX - a.oldOffsetX) * 100.0 / a.frameWidth;
    out.y += (newOffsetY - a.oldOffsetY) * 100.0 / a.frameHeight;
    return out;
}

static inline OffsetPercent compensatedResizeOffset(const ResizeAnchor &a)
{
    OffsetPercent out;
    if (a.frameWidth <= 0.0 || a.frameHeight <= 0.0)
        return out;
    const double dx = (a.newScaleX - a.oldScaleX) * (a.oppositeX - a.centerX);
    const double dy = (a.newScaleY - a.oldScaleY) * (a.oppositeY - a.centerY);
    const double displayX = dx * a.rotationCos - dy * a.rotationSin;
    const double displayY = dx * a.rotationSin + dy * a.rotationCos;
    out.x = a.oldOffsetXPct - displayX * 100.0 / a.frameWidth;
    out.y = a.oldOffsetYPct - displayY * 100.0 / a.frameHeight;
    return out;
}
