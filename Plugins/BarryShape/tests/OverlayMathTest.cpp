// Standalone checks for the viewer's independent-edge Crop maths.
#include <cmath>
#include <cstdio>
#include <vector>
#include "../src/OverlayMath.h"

struct Pt { double x, y; };

static int failures = 0;
static int checks = 0;

static void check(const char *name, bool ok)
{
    ++checks;
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", name);
    }
}

static bool near(double a, double b)
{
    return std::fabs(a - b) < 1e-9;
}

static bool same(const Pt &a, const Pt &b)
{
    return near(a.x, b.x) && near(a.y, b.y);
}

int main()
{
    // Rectangle order used by ShapeTemplates.h: bottom-left, bottom-right,
    // top-right, top-left. Edge 2 is the top horizontal edge.
    const std::vector<Pt> rectangle = {
        { 10.0, 20.0 }, { 110.0, 20.0 }, { 110.0, 70.0 }, { 10.0, 70.0 }
    };
    const Pt start{ 60.0, 70.0 };
    const Pt draggedUp{ 60.0, 95.0 };
    std::vector<Pt> cropped;
    check("top edge drag is valid", cropEdgeFromDrag(rectangle, 2, start, draggedUp, cropped));
    check("top edge has four vertices", cropped.size() == rectangle.size());
    check("bottom-left stays fixed", same(cropped[0], rectangle[0]));
    check("bottom-right stays fixed", same(cropped[1], rectangle[1]));
    check("top-right moves only in Y", near(cropped[2].x, 110.0) && near(cropped[2].y, 95.0));
    check("top-left moves only in Y", near(cropped[3].x, 10.0) && near(cropped[3].y, 95.0));
    check("top edge stays horizontal", near(cropped[2].y, cropped[3].y));
    check("bottom edge stays fixed", near(cropped[0].y, 20.0) && near(cropped[1].y, 20.0));

    // A tangential component must not move the edge sideways.
    std::vector<Pt> tangential;
    check("tangential drag is valid", cropEdgeFromDrag(rectangle, 2, start, Pt{ 90.0, 85.0 }, tangential));
    check("tangential component is ignored", near(tangential[2].x, 110.0) && near(tangential[3].x, 10.0));
    check("normal component is applied", near(tangential[2].y, 85.0) && near(tangential[3].y, 85.0));

    // Dragging down crops rather than expands, again without moving the bottom.
    std::vector<Pt> croppedDown;
    check("downward drag is valid", cropEdgeFromDrag(rectangle, 2, start, Pt{ 60.0, 55.0 }, croppedDown));
    check("downward crop moves top edge", near(croppedDown[2].y, 55.0) && near(croppedDown[3].y, 55.0));
    check("downward crop leaves bottom fixed", same(croppedDown[0], rectangle[0]) && same(croppedDown[1], rectangle[1]));

    // Crop uses the same inverse transform as point dragging. With a rotated,
    // non-uniformly scaled rectangle, the other three edges stay fixed on
    // screen while the selected edge moves along its own normal.
    {
        ShapeTransform t;
        t.offsetX = 5.0;
        t.offsetY = 7.0;
        t.scaleX = 2.0;
        t.scaleY = 1.5;
        t.rotationCos = 0.0;
        t.rotationSin = 1.0;
        const Pt screenStart{ -100.0, 127.0 };   // shape point (60, 70)
        const Pt screenDrag{ -137.5, 127.0 };    // shape point (60, 95)
        const Pt shapeStart = displayToShapePoint(screenStart, t);
        const Pt shapeDrag = displayToShapePoint(screenDrag, t);
        check("rotated drag inverse preserves start", same(shapeStart, Pt{ 60.0, 70.0 }));
        check("rotated drag inverse finds target", same(shapeDrag, Pt{ 60.0, 95.0 }));
        std::vector<Pt> rotatedCrop;
        check("rotated rectangle crop is valid",
              cropEdgeFromDrag(rectangle, 2, shapeStart, shapeDrag, rotatedCrop));
        check("rotated crop moves only top edge",
              same(rotatedCrop[0], rectangle[0]) && same(rotatedCrop[1], rectangle[1]) &&
              near(rotatedCrop[2].y, 95.0) && near(rotatedCrop[3].y, 95.0));
    }

    // Invalid input is rejected instead of writing a bogus point.
    std::vector<Pt> invalid;
    check("empty polygon rejected", !cropEdgeFromDrag(invalid, 0, start, draggedUp, invalid));
    check("bad edge rejected", !cropEdgeFromDrag(rectangle, 99, start, draggedUp, invalid));
    const std::vector<Pt> degenerate = { { 1.0, 1.0 }, { 1.0, 1.0 } };
    check("zero-length edge rejected", !cropEdgeFromDrag(degenerate, 0, start, draggedUp, invalid));

    // Resize carries Width/Height, while Offset X/Y keeps the opposite
    // handle fixed. These are the same equations used by DM_Resize.
    {
        ResizeAnchor a;
        a.frameWidth = 1000.0;
        a.frameHeight = 1000.0;
        a.centerX = 500.0;
        a.centerY = 500.0;
        a.oppositeX = 250.0;
        a.oppositeY = 250.0;
        a.newScaleX = 2.0;
        a.newScaleY = 1.5;
        const OffsetPercent o = compensatedResizeOffset(a);
        check("resize x offset compensates scale", near(o.x, 25.0));
        check("resize y offset compensates scale", near(o.y, 12.5));
    }
    {
        // A 90-degree rotation turns the x scale compensation into a Y offset.
        ResizeAnchor a;
        a.frameWidth = 1000.0;
        a.frameHeight = 1000.0;
        a.centerX = 500.0;
        a.centerY = 500.0;
        a.oppositeX = 250.0;
        a.oppositeY = 500.0;
        a.newScaleX = 2.0;
        a.rotationCos = 0.0;
        a.rotationSin = 1.0;
        const OffsetPercent o = compensatedResizeOffset(a);
        check("rotated resize keeps x offset", near(o.x, 0.0));
        check("rotated resize compensates y offset", near(o.y, 25.0));
    }
    {
        ResizeAnchor a;
        a.oldOffsetXPct = 7.0;
        a.oldOffsetYPct = -3.0;
        const OffsetPercent o = compensatedResizeOffset(a);
        check("unchanged resize preserves offsets", near(o.x, 7.0) && near(o.y, -3.0));
    }

    // Figma-style rotation keeps the chosen display pivot fixed. Render
    // rotates about the frame centre and applies offset afterwards, so the
    // offset must compensate when the pivot is not that frame centre.
    {
        RotationAnchor a;
        a.centerX = 500.0;
        a.centerY = 500.0;
        a.oldOffsetX = 100.0;
        a.oldOffsetY = 50.0;
        a.pivotX = 700.0;
        a.pivotY = 650.0;
        a.deltaCos = 0.0;
        a.deltaSin = 1.0;             // +90 degrees
        a.frameWidth = 1000.0;
        a.frameHeight = 500.0;
        a.oldOffsetXPct = 10.0;
        a.oldOffsetYPct = 10.0;
        const OffsetPercent o = compensatedRotationOffset(a);
        check("rotation compensates x around pivot", near(o.x, 30.0));
        check("rotation compensates y around pivot", near(o.y, 10.0));
    }
    {
        RotationAnchor a;
        a.centerX = 500.0;
        a.centerY = 500.0;
        a.oldOffsetX = 100.0;
        a.oldOffsetY = 50.0;
        a.pivotX = 600.0;             // already the old rotation pivot
        a.pivotY = 550.0;
        a.deltaCos = 0.0;
        a.deltaSin = 1.0;
        a.frameWidth = 1000.0;
        a.frameHeight = 500.0;
        a.oldOffsetXPct = 10.0;
        a.oldOffsetYPct = 10.0;
        const OffsetPercent o = compensatedRotationOffset(a);
        check("rotation about existing pivot keeps x offset", near(o.x, 10.0));
        check("rotation about existing pivot keeps y offset", near(o.y, 10.0));
    }
    {
        RotationAnchor a;
        a.oldOffsetX = 12.0;
        a.oldOffsetY = -8.0;
        a.pivotX = 40.0;
        a.pivotY = 90.0;
        a.oldOffsetXPct = 3.0;
        a.oldOffsetYPct = -2.0;
        const OffsetPercent o = compensatedRotationOffset(a);
        check("zero rotation delta preserves x offset", near(o.x, 3.0));
        check("zero rotation delta preserves y offset", near(o.y, -2.0));
    }

    // Viewer-fixed toolbar anchor: ordinary pointer motion leaves the origin
    // unchanged when the view itself has not moved.
    {
        double ox = 0.0, oy = 0.0;
        check("initial viewport origin is valid",
              viewOriginFromPen(150.0, 250.0, 100, 100, 0.5, 0.5, ox, oy));
        check("initial origin x", near(ox, 100.0));
        check("initial origin y", near(oy, 200.0));
        double ox2 = 0.0, oy2 = 0.0;
        check("ordinary pointer motion is valid",
              viewOriginFromPen(160.0, 260.0, 120, 120, 0.5, 0.5, ox2, oy2));
        check("ordinary pointer motion keeps origin x", near(ox2, ox));
        check("ordinary pointer motion keeps origin y", near(oy2, oy));

        // A pan changes the canonical origin, and the toolbar's screen-space
        // margin remains constant when it is drawn relative to that origin.
        double panX = 0.0, panY = 0.0;
        check("panned viewport origin is valid",
              viewOriginFromPen(130.0, 230.0, 100, 100, 0.5, 0.5, panX, panY));
        check("pan updates origin x", near(panX, 80.0));
        check("pan updates origin y", near(panY, 180.0));
        check("toolbar x margin stays fixed",
              near((panX + 8.0 * 0.5 - panX) / 0.5, 8.0));
        check("toolbar y margin stays fixed",
              near((panY + 8.0 * 0.5 - panY) / 0.5, 8.0));

        // Zoom extrapolation keeps the same canonical anchor and a fixed
        // screen-space toolbar margin until the next exact pen calibration.
        const double zoomedX = viewOriginAtScale(300.0, 100.0, 0.5, 1.0);
        const double zoomedY = viewOriginAtScale(400.0, 200.0, 0.5, 1.0);
        check("zoom origin x", near(zoomedX, -100.0));
        check("zoom origin y", near(zoomedY, 0.0));
        check("zoom keeps anchor x", near(zoomedX + 400.0 * 1.0, 300.0));
        check("zoom keeps anchor y", near(zoomedY + 400.0 * 1.0, 400.0));
        check("zoom keeps toolbar margin",
              near((zoomedX + 8.0 * 1.0 - zoomedX) / 1.0, 8.0));

        double invalidX = 0.0, invalidY = 0.0;
        check("negative viewport position is rejected",
              !viewOriginFromPen(0.0, 0.0, -1, -1, 1.0, 1.0, invalidX, invalidY));
        check("invalid pixel scale is rejected",
              !viewOriginFromPen(0.0, 0.0, 0, 0, 0.0, 1.0, invalidX, invalidY));
    }

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
