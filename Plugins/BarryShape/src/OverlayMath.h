// OverlayMath.h
// Pure geometry for viewer interactions. Kept independent of OFX so the
// important Crop behaviour can be tested without Resolve or a graphics host.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

// The canonical projection reported by OpenGL. originX/Y is the canonical
// point at the bottom-left of the GL viewport; pixelScale is canonical units
// per viewport pixel. This is deliberately independent of pen properties:
// host pen/viewport mappings can differ and are not used for calibration.
struct ViewerProjection {
    bool valid = false;
    double originX = 0.0, originY = 0.0;
    double pixelScaleX = 1.0, pixelScaleY = 1.0;
    double reportedScaleX = 1.0, reportedScaleY = 1.0;
    int viewportX = 0, viewportY = 0;
    int viewportWidth = 0, viewportHeight = 0;
};

// Compute the viewport projection from column-major GL_MODELVIEW_MATRIX and
// GL_PROJECTION_MATRIX values. Resolve's viewer uses an axis-aligned
// orthographic projection; perspective and rotated/skewed projections are
// rejected rather than being used to place a control inaccurately.
static inline bool viewerProjectionFromGl(const double model[16],
                                          const double projection[16],
                                          const int viewport[4],
                                          ViewerProjection &out)
{
    if (!model || !projection || !viewport || viewport[2] <= 0 || viewport[3] <= 0)
        return false;

    double matrix[16] = {};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            for (int k = 0; k < 4; ++k)
                matrix[col * 4 + row] += projection[k * 4 + row] * model[col * 4 + k];
        }
    }

    for (double value : matrix) {
        if (!std::isfinite(value))
            return false;
    }
    const double q = matrix[15];
    const double eps = 1e-12;
    if (!std::isfinite(q) || std::fabs(q) < eps ||
        std::fabs(matrix[3]) > eps || std::fabs(matrix[7]) > eps ||
        std::fabs(matrix[0]) < eps || std::fabs(matrix[5]) < eps ||
        std::fabs(matrix[4]) > std::fabs(matrix[0]) * 1e-3 ||
        std::fabs(matrix[1]) > std::fabs(matrix[5]) * 1e-3)
        return false;

    const double pixelsPerUnitX = viewport[2] * 0.5 * matrix[0] / q;
    const double pixelsPerUnitY = viewport[3] * 0.5 * matrix[5] / q;
    if (!std::isfinite(pixelsPerUnitX) || !std::isfinite(pixelsPerUnitY) ||
        pixelsPerUnitX <= 0.0 || pixelsPerUnitY <= 0.0)
        return false;

    ViewerProjection candidate;
    candidate.originX = -(matrix[12] + q) / matrix[0];
    candidate.originY = -(matrix[13] + q) / matrix[5];
    candidate.pixelScaleX = 1.0 / pixelsPerUnitX;
    candidate.pixelScaleY = 1.0 / pixelsPerUnitY;
    candidate.viewportX = viewport[0];
    candidate.viewportY = viewport[1];
    candidate.viewportWidth = viewport[2];
    candidate.viewportHeight = viewport[3];
    candidate.valid = std::isfinite(candidate.originX) &&
                      std::isfinite(candidate.originY) &&
                      std::isfinite(candidate.pixelScaleX) &&
                      std::isfinite(candidate.pixelScaleY) &&
                      candidate.pixelScaleX > 0.0 && candidate.pixelScaleY > 0.0;
    if (candidate.valid)
        out = candidate;
    return candidate.valid;
}

// Convert a canonical point back to bottom-left GL viewport coordinates.
// This is useful for validating a projection without involving a window or a
// pointer event.
static inline bool viewerProjectionToViewport(const ViewerProjection &projection,
                                              double canonicalX, double canonicalY,
                                              double &viewportX, double &viewportY)
{
    if (!projection.valid || !std::isfinite(canonicalX) || !std::isfinite(canonicalY) ||
        projection.pixelScaleX <= 0.0 || projection.pixelScaleY <= 0.0)
        return false;
    viewportX = projection.viewportX +
                (canonicalX - projection.originX) / projection.pixelScaleX;
    viewportY = projection.viewportY +
                (canonicalY - projection.originY) / projection.pixelScaleY;
    return std::isfinite(viewportX) && std::isfinite(viewportY);
}

static inline bool viewerProjectionMatchesReportedScale(const ViewerProjection &projection,
                                                        double pixelScaleX, double pixelScaleY)
{
    if (!projection.valid || !std::isfinite(pixelScaleX) || !std::isfinite(pixelScaleY) ||
        pixelScaleX <= 0.0 || pixelScaleY <= 0.0 ||
        !std::isfinite(projection.reportedScaleX) || !std::isfinite(projection.reportedScaleY) ||
        projection.reportedScaleX <= 0.0 || projection.reportedScaleY <= 0.0)
        return false;
    // Use a relative tolerance. An absolute epsilon around 1 would accept
    // almost every scale at high zoom, where PixelScale is very small.
    const double toleranceX = 1e-12 + 1e-6 * std::fabs(pixelScaleX);
    const double toleranceY = 1e-12 + 1e-6 * std::fabs(pixelScaleY);
    return std::fabs(projection.reportedScaleX - pixelScaleX) <= toleranceX &&
           std::fabs(projection.reportedScaleY - pixelScaleY) <= toleranceY;
}

// Check that the GL viewport and OFX's reported PixelScale describe the same
// zoom. A uniform density ratio is allowed for HiDPI viewports; different x/y
// ratios or an unrelated scale are rejected instead of moving the toolbar to
// an unrelated context's origin.
static inline bool viewerProjectionConsistentWithReportedScale(const ViewerProjection &projection,
                                                               double pixelScaleX, double pixelScaleY)
{
    if (!projection.valid || !std::isfinite(pixelScaleX) || !std::isfinite(pixelScaleY) ||
        pixelScaleX <= 0.0 || pixelScaleY <= 0.0 ||
        !std::isfinite(projection.pixelScaleX) || !std::isfinite(projection.pixelScaleY) ||
        projection.pixelScaleX <= 0.0 || projection.pixelScaleY <= 0.0)
        return false;
    const double densityX = projection.pixelScaleX / pixelScaleX;
    const double densityY = projection.pixelScaleY / pixelScaleY;
    if (!std::isfinite(densityX) || !std::isfinite(densityY) ||
        densityX < 0.25 || densityX > 4.0 || densityY < 0.25 || densityY > 4.0)
        return false;
    const double tolerance = 1e-3 * std::max(1.0, std::max(std::fabs(densityX), std::fabs(densityY)));
    return std::fabs(densityX - densityY) <= tolerance;
}

// Legacy Crop and Edge parameters perform the same operation. ADD PT has
// priority when an old project has more than one mode enabled.
static inline bool edgeEditActive(bool addPointMode, bool cropMode, bool legacyEdgeMode)
{
    return !addPointMode && (cropMode || legacyEdgeMode);
}

// Snap a display-space point to the viewer's pixel grid. PixelScale is the
// number of canonical display units in one screen pixel. Origin defaults to
// canonical zero; a cached viewer projection can supply its actual origin.
template <class P>
static inline P snapPointToPixelGrid(const P &point, double pixelScaleX, double pixelScaleY,
                                     double originX = 0.0, double originY = 0.0)
{
    P out = point;
    if (!std::isfinite(point.x) || !std::isfinite(point.y) ||
        !std::isfinite(pixelScaleX) || !std::isfinite(pixelScaleY) ||
        !std::isfinite(originX) || !std::isfinite(originY) ||
        pixelScaleX <= 0.0 || pixelScaleY <= 0.0)
        return out;
    // Anchor the grid to the viewer origin, not to canonical coordinate zero;
    // otherwise panning the viewer would move the snapping grid.
    const double x = originX + std::round((point.x - originX) / pixelScaleX) * pixelScaleX;
    const double y = originY + std::round((point.y - originY) / pixelScaleY) * pixelScaleY;
    if (std::isfinite(x)) out.x = x;
    if (std::isfinite(y)) out.y = y;
    return out;
}

// Snap a dragged point to nearby horizontal/vertical guides through its
// neighboring vertices. At most one axis is changed: snapping both axes at a
// rectangle corner would prevent the corner from moving at all.
template <class P>
static inline P snapPointToGuides(const std::vector<P> &points, std::size_t index,
                                  const P &cursor, double pixelScaleX, double pixelScaleY,
                                  double guideDistance, double originX = 0.0, double originY = 0.0)
{
    P target = snapPointToPixelGrid(cursor, pixelScaleX, pixelScaleY, originX, originY);
    if (points.size() < 2 || index >= points.size() ||
        !std::isfinite(target.x) || !std::isfinite(target.y) ||
        !std::isfinite(guideDistance) || guideDistance < 0.0)
        return target;
    const P &original = points[index];
    if (!std::isfinite(original.x) || !std::isfinite(original.y))
        return target;

    struct Candidate {
        int axis = 0; // 0 locks X to a vertical guide; 1 locks Y to a horizontal guide
        double value = 0.0;
        double distance = 0.0;
    };
    bool haveCandidate = false;
    Candidate best;
    const double epsilon = 1e-9 * std::max(1.0, guideDistance);
    auto consider = [&](int axis, double value) {
        if (!std::isfinite(value))
            return;
        // The threshold is measured from the actual cursor, before pixel
        // rounding; the rounded target is used for the other, unsnapped axis.
        const double distance = axis == 0 ? std::fabs(cursor.x - value)
                                          : std::fabs(cursor.y - value);
        if (!std::isfinite(distance) || distance > guideDistance)
            return;
        Candidate candidate{ axis, value, distance };
        if (!haveCandidate || distance < best.distance - epsilon) {
            best = candidate;
            haveCandidate = true;
            return;
        }
        if (std::fabs(distance - best.distance) <= epsilon && axis != best.axis) {
            // For a tie, preserve the edge suggested by the drag direction:
            // horizontal movement prefers a horizontal guide (lock Y).
            const bool preferLockY = std::fabs(target.x - original.x) >=
                                     std::fabs(target.y - original.y);
            if ((axis == 1 && preferLockY) || (axis == 0 && !preferLockY))
                best = candidate;
        }
    };

    const std::size_t n = points.size();
    const std::size_t neighbors[2] = { (index + n - 1) % n, (index + 1) % n };
    for (std::size_t neighbor : neighbors) {
        const P &point = points[neighbor];
        if (!std::isfinite(point.x) || !std::isfinite(point.y))
            continue;
        consider(0, point.x);
        consider(1, point.y);
    }
    if (haveCandidate) {
        if (best.axis == 0) target.x = best.value;
        else                target.y = best.value;
    }
    return target;
}

// A possible new vertex on a polygon edge. insertAt is the position at which
// the vertex should be inserted in the point array (edge + 1, including the
// closing edge). The point is projected onto the segment, not merely copied
// from the cursor, so a hover preview and the actual insertion agree exactly.
template <class P>
struct EdgeInsertion {
    std::size_t edge = 0;
    std::size_t insertAt = 0;
    P point{};
    double distanceSq = 0.0;
};

template <class P>
static inline bool nearestEdgeInsertion(const std::vector<P> &points,
                                        const P &cursor,
                                        double maxDistance,
                                        EdgeInsertion<P> &out)
{
    if (points.size() < 2 || !std::isfinite(cursor.x) || !std::isfinite(cursor.y) ||
        !std::isfinite(maxDistance) || maxDistance < 0.0)
        return false;
    const double maxDistanceSq = maxDistance * maxDistance;
    if (!std::isfinite(maxDistanceSq))
        return false;

    const std::size_t n = points.size();
    const std::size_t edgeCount = n >= 3 ? n : 1; // two points form one open segment
    double best = maxDistanceSq;
    bool found = false;
    EdgeInsertion<P> candidate;
    for (std::size_t i = 0; i < edgeCount; ++i) {
        const P &a = points[i];
        const P &b = points[(i + 1) % n];
        if (!std::isfinite(a.x) || !std::isfinite(a.y) ||
            !std::isfinite(b.x) || !std::isfinite(b.y))
            continue;
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double len2 = dx * dx + dy * dy;
        double t = len2 > 1e-24
            ? ((cursor.x - a.x) * dx + (cursor.y - a.y) * dy) / len2
            : 0.0;
        t = std::max(0.0, std::min(1.0, t));
        P closest = a;
        closest.x = a.x + t * dx;
        closest.y = a.y + t * dy;
        const double cx = closest.x - cursor.x;
        const double cy = closest.y - cursor.y;
        const double d2 = cx * cx + cy * cy;
        if (std::isfinite(d2) && d2 <= best) {
            best = d2;
            candidate.edge = i;
            candidate.insertAt = i + 1;
            candidate.point = closest;
            candidate.distanceSq = d2;
            found = true;
        }
    }
    if (found)
        out = candidate;
    return found;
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
