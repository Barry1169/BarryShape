// OverlayMath.h
// Pure geometry for viewer interactions. Kept independent of OFX so the
// important Crop behaviour can be tested without Resolve or a graphics host.
#pragma once
#include <cmath>
#include <cstddef>
#include <vector>

// Viewer anchoring uses the cursor's actual position in the viewer window,
// not Resolve's PenViewportPosition. Cursor coordinates are top-left based;
// the resulting origin is canonical display space at the viewer's bottom-left.
struct ViewerAnchor {
    bool valid = false;
    double originX = 0.0, originY = 0.0;
    double scaleX = 1.0, scaleY = 1.0;
    double referencePenX = 0.0, referencePenY = 0.0;
    int referenceCursorX = 0, referenceCursorY = 0;
    int viewportWidth = 0, viewportHeight = 0;
    double reportedScaleX = 1.0, reportedScaleY = 1.0;
};

static inline bool viewerAnchorFromCursor(double penX, double penY,
                                           int cursorX, int cursorY,
                                           int viewportWidth, int viewportHeight,
                                           double pixelScaleX, double pixelScaleY,
                                           ViewerAnchor &out)
{
    if (!std::isfinite(penX) || !std::isfinite(penY) ||
        !std::isfinite(pixelScaleX) || !std::isfinite(pixelScaleY) ||
        pixelScaleX <= 0.0 || pixelScaleY <= 0.0 ||
        viewportWidth <= 0 || viewportHeight <= 0 ||
        cursorX < 0 || cursorY < 0 ||
        cursorX >= viewportWidth || cursorY >= viewportHeight)
        return false;

    ViewerAnchor candidate;
    const double viewportY = static_cast<double>(viewportHeight - 1 - cursorY);
    candidate.originX = penX - cursorX * pixelScaleX;
    candidate.originY = penY - viewportY * pixelScaleY;
    candidate.scaleX = pixelScaleX;
    candidate.scaleY = pixelScaleY;
    candidate.referencePenX = penX;
    candidate.referencePenY = penY;
    candidate.referenceCursorX = cursorX;
    candidate.referenceCursorY = cursorY;
    candidate.viewportWidth = viewportWidth;
    candidate.viewportHeight = viewportHeight;
    candidate.reportedScaleX = pixelScaleX;
    candidate.reportedScaleY = pixelScaleY;
    candidate.valid = std::isfinite(candidate.originX) && std::isfinite(candidate.originY);
    if (candidate.valid)
        out = candidate;
    return candidate.valid;
}

// A wheel zoom can arrive as a Draw before the next pen event. Keep the last
// cursor reference point fixed while applying the new reported scale. This is
// only an interim transform; the next real cursor sample replaces it exactly.
static inline bool viewerAnchorAtScale(const ViewerAnchor &anchor,
                                       double pixelScaleX, double pixelScaleY,
                                       ViewerAnchor &out)
{
    if (!anchor.valid || anchor.viewportHeight <= 0 ||
        !std::isfinite(pixelScaleX) || !std::isfinite(pixelScaleY) ||
        pixelScaleX <= 0.0 || pixelScaleY <= 0.0)
        return false;

    ViewerAnchor candidate = anchor;
    const double referenceViewportY =
        static_cast<double>(anchor.viewportHeight - 1 - anchor.referenceCursorY);
    candidate.originX = anchor.referencePenX - anchor.referenceCursorX * pixelScaleX;
    candidate.originY = anchor.referencePenY - referenceViewportY * pixelScaleY;
    candidate.scaleX = pixelScaleX;
    candidate.scaleY = pixelScaleY;
    candidate.reportedScaleX = pixelScaleX;
    candidate.reportedScaleY = pixelScaleY;
    candidate.valid = std::isfinite(candidate.originX) && std::isfinite(candidate.originY);
    if (candidate.valid)
        out = candidate;
    return candidate.valid;
}

// Convert an actual top-left cursor position back to the canonical display
// space used by the shared toolbar rectangles.
static inline bool viewerAnchorCanonical(const ViewerAnchor &anchor,
                                         int cursorX, int cursorY,
                                         double &canonicalX, double &canonicalY)
{
    if (!anchor.valid || anchor.viewportHeight <= 0 ||
        cursorX < 0 || cursorY < 0 ||
        cursorX >= anchor.viewportWidth || cursorY >= anchor.viewportHeight)
        return false;
    canonicalX = anchor.originX + cursorX * anchor.scaleX;
    canonicalY = anchor.originY +
                 static_cast<double>(anchor.viewportHeight - 1 - cursorY) * anchor.scaleY;
    return std::isfinite(canonicalX) && std::isfinite(canonicalY);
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
