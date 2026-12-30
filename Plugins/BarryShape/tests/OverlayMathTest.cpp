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

    // Viewer anchoring starts with an actual top-left window cursor, not the
    // host's PenViewportPosition. Recover the canonical bottom-left origin.
    {
        ViewerAnchor anchor;
        const int width = 800, height = 600;
        const double scaleX = 0.5, scaleY = 0.25;
        const double originX = 40.0, originY = 60.0;
        const int cursorX = 100, cursorY = 200;
        const double viewportY = height - 1 - cursorY;
        const double penX = originX + cursorX * scaleX;
        const double penY = originY + viewportY * scaleY;
        check("cursor anchor is valid",
              viewerAnchorFromCursor(penX, penY, cursorX, cursorY,
                                     width, height, scaleX, scaleY, anchor));
        check("cursor anchor origin x", near(anchor.originX, originX));
        check("cursor anchor origin y", near(anchor.originY, originY));
        check("cursor anchor retains scale", near(anchor.scaleX, scaleX) && near(anchor.scaleY, scaleY));

        double canonicalX = 0.0, canonicalY = 0.0;
        check("cursor maps back to canonical pen",
              viewerAnchorCanonical(anchor, cursorX, cursorY, canonicalX, canonicalY) &&
              near(canonicalX, penX) && near(canonicalY, penY));

        const int secondX = 120, secondY = 220;
        const double secondPenX = originX + secondX * scaleX;
        const double secondPenY = originY + (height - 1 - secondY) * scaleY;
        ViewerAnchor second;
        check("ordinary pointer motion keeps origin",
              viewerAnchorFromCursor(secondPenX, secondPenY, secondX, secondY,
                                     width, height, scaleX, scaleY, second) &&
              near(second.originX, anchor.originX) && near(second.originY, anchor.originY));

        ViewerAnchor zoomed;
        check("zoom anchor is valid", viewerAnchorAtScale(anchor, 1.0, 0.5, zoomed));
        check("zoom preserves reference point",
              viewerAnchorCanonical(zoomed, anchor.referenceCursorX, anchor.referenceCursorY,
                                    canonicalX, canonicalY) &&
              near(canonicalX, anchor.referencePenX) && near(canonicalY, anchor.referencePenY));
        check("zoom updates reported scale", near(zoomed.scaleX, 1.0) && near(zoomed.scaleY, 0.5));

        ViewerAnchor invalidAnchor;
        check("cursor outside viewport is rejected",
              !viewerAnchorFromCursor(penX, penY, width, cursorY,
                                      width, height, scaleX, scaleY, invalidAnchor));
        check("zero pixel scale is rejected",
              !viewerAnchorFromCursor(penX, penY, cursorX, cursorY,
                                      width, height, 0.0, scaleY, invalidAnchor));
        check("invalid zoom scale is rejected",
              !viewerAnchorAtScale(anchor, NAN, 0.5, invalidAnchor));
    }

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
