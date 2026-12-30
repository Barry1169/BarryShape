// Standalone checks for Crop edge maths and ADD PT insertion maths.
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

    // OpenGL viewport projection used by the screen-fixed toolbar. These
    // matrices describe two pixels per canonical x unit and three per y unit,
    // with canonical (100,200) at the viewport's bottom-left.
    {
        double model[16] = {};
        double projection[16] = {};
        for (int i = 0; i < 4; ++i)
            model[i * 4 + i] = 1.0;
        const int viewport[4] = { 12, 20, 800, 600 };
        projection[0] = 2.0 * 2.0 / viewport[2];
        projection[5] = 2.0 * 3.0 / viewport[3];
        projection[12] = -1.0 - 2.0 * 100.0 * 2.0 / viewport[2];
        projection[13] = -1.0 - 2.0 * 200.0 * 3.0 / viewport[3];
        projection[15] = 1.0;
        ViewerProjection p;
        check("GL projection is accepted", viewerProjectionFromGl(model, projection, viewport, p));
        check("GL projection finds canonical viewport origin",
              near(p.originX, 100.0) && near(p.originY, 200.0));
        check("GL projection finds canonical pixel scale",
              near(p.pixelScaleX, 0.5) && near(p.pixelScaleY, 1.0 / 3.0));
        check("GL projection retains viewport rectangle",
              p.viewportX == 12 && p.viewportY == 20 &&
              p.viewportWidth == 800 && p.viewportHeight == 600);
        double panModel[16];
        std::copy(model, model + 16, panModel);
        panModel[12] = 30.0;
        panModel[13] = -20.0;
        ViewerProjection pan;
        check("modelview pan is composed with projection",
              viewerProjectionFromGl(panModel, projection, viewport, pan) &&
              near(pan.originX, 70.0) && near(pan.originY, 220.0) &&
              near(pan.pixelScaleX, p.pixelScaleX) && near(pan.pixelScaleY, p.pixelScaleY));
        double vx = 0.0, vy = 0.0;
        check("canonical origin maps to viewport bottom-left",
              viewerProjectionToViewport(p, 100.0, 200.0, vx, vy) &&
              near(vx, 12.0) && near(vy, 20.0));
        check("canonical point maps with projection scale",
              viewerProjectionToViewport(p, 110.0, 210.0, vx, vy) &&
              near(vx, 32.0) && near(vy, 50.0));
        p.reportedScaleX = 0.5;
        p.reportedScaleY = 1.0 / 3.0;
        check("reported scale match is accepted",
              viewerProjectionMatchesReportedScale(p, 0.5, 1.0 / 3.0));
        check("changed reported scale is rejected",
              !viewerProjectionMatchesReportedScale(p, 1.0, 1.0 / 3.0));
        check("matching GL and OFX scales are consistent",
              viewerProjectionConsistentWithReportedScale(p, 0.5, 1.0 / 3.0));
        ViewerProjection hidpi = p;
        hidpi.pixelScaleX *= 0.5;
        hidpi.pixelScaleY *= 0.5;
        check("uniform HiDPI density is consistent",
              viewerProjectionConsistentWithReportedScale(hidpi, 0.5, 1.0 / 3.0));
        ViewerProjection nonUniform = hidpi;
        nonUniform.pixelScaleX *= 2.0;
        check("non-uniform GL/OFX scale mismatch is rejected",
              !viewerProjectionConsistentWithReportedScale(nonUniform, 0.5, 1.0 / 3.0));
        check("unrelated GL scale is rejected",
              !viewerProjectionConsistentWithReportedScale(p, 4.0, 4.0));
        p.reportedScaleX = 1e-8;
        p.reportedScaleY = 2e-8;
        check("high-zoom scale match uses relative tolerance",
              viewerProjectionMatchesReportedScale(p, 1e-8, 2e-8));
        check("high-zoom scale change is not hidden by absolute epsilon",
              !viewerProjectionMatchesReportedScale(p, 2e-8, 2e-8));

        double badProjection[16];
        std::copy(projection, projection + 16, badProjection);
        badProjection[3] = 0.01; // perspective is not a safe toolbar mapping
        ViewerProjection invalid;
        check("perspective projection is rejected",
              !viewerProjectionFromGl(model, badProjection, viewport, invalid));
        std::copy(projection, projection + 16, badProjection);
        badProjection[4] = 0.001; // rotated/skewed x projection
        check("skewed projection is rejected",
              !viewerProjectionFromGl(model, badProjection, viewport, invalid));
        const int badViewport[4] = { 0, 0, 0, 600 };
        check("empty viewport is rejected",
              !viewerProjectionFromGl(model, projection, badViewport, invalid));
        check("null matrices are rejected",
              !viewerProjectionFromGl(nullptr, projection, viewport, invalid));
    }

    // Regression values from BarryBgRemover's viewport-toolbar test. The
    // toolbar origin is eight viewport pixels inside the bottom-left corner.
    {
        double model[16] = { 1, 0, 0, 0, 0, 1, 0, 0,
                             0, 0, 1, 0, 0, 0, 0, 1 };
        double projection[16] = { 0.005, 0, 0, 0,
                                  0, 2.0 / 300.0, 0, 0,
                                  0, 0, 1, 0,
                                  0, -5.0 / 3.0, 0, 1 };
        const int viewport[4] = { 12, 20, 800, 600 };
        ViewerProjection p;
        check("BgRemover reference projection is accepted",
              viewerProjectionFromGl(model, projection, viewport, p));
        check("BgRemover reference origin and scale match",
              near(p.originX, -200.0) && near(p.originY, 100.0) &&
              near(p.pixelScaleX, 0.5) && near(p.pixelScaleY, 0.5));
        double x = 0.0, y = 0.0;
        check("BgRemover toolbar margin maps correctly",
              viewerProjectionToViewport(p, p.originX + 8.0 * p.pixelScaleX,
                                         p.originY + 8.0 * p.pixelScaleY, x, y) &&
              near(x, 20.0) && near(y, 28.0));
    }

    // Legacy Crop/Edge values retain their editing behaviour for old projects.
    check("legacy Edge still enables independent edge dragging",
          edgeEditActive(false, false, true));
    check("ADD PT overrides a saved legacy Edge value",
          !edgeEditActive(true, false, true));
    check("ADD PT overrides every simultaneously saved edit mode",
          !edgeEditActive(true, true, true));
    check("CROP enables independent edge dragging",
          edgeEditActive(false, true, false));
    check("no edit mode leaves edge dragging off",
          !edgeEditActive(false, false, false));

    // ADD PT hover and insertion use the same projected edge point.
    {
        std::vector<Pt> square = { { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } };
        EdgeInsertion<Pt> insertion;
        check("nearest edge insertion is found",
              nearestEdgeInsertion(square, Pt{ 5, 2 }, 3.0, insertion));
        check("insertion is projected onto the edge",
              near(insertion.point.x, 5.0) && near(insertion.point.y, 0.0));
        check("insertion index follows the hovered edge",
              insertion.edge == 0 && insertion.insertAt == 1);
        check("closing edge inserts at the end",
              nearestEdgeInsertion(square, Pt{ -2, 5 }, 3.0, insertion) &&
              insertion.edge == 3 && insertion.insertAt == 4 &&
              near(insertion.point.x, 0.0) && near(insertion.point.y, 5.0));
        check("hover outside the edge radius is rejected",
              !nearestEdgeInsertion(square, Pt{ 5, 5 }, 1.0, insertion));
        check("non-finite hover is rejected",
              !nearestEdgeInsertion(square, Pt{ NAN, 0 }, 3.0, insertion));

        std::vector<Pt> line = { { 0, 0 }, { 10, 0 } };
        check("two-point shapes use one open segment",
              nearestEdgeInsertion(line, Pt{ 5, 2 }, 3.0, insertion) &&
              insertion.insertAt == 1 && near(insertion.point.x, 5.0) &&
              near(insertion.point.y, 0.0));
    }

    // Point dragging snaps to pixels and then to nearby horizontal/vertical
    // guides without locking both axes at a corner.
    {
        std::vector<Pt> square = { { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } };
        Pt snapped = snapPointToPixelGrid(Pt{ 5.2, 2.2 }, 1.0, 1.0);
        check("point drag snaps to whole pixels", same(snapped, Pt{ 5, 2 }));
        snapped = snapPointToPixelGrid(Pt{ 5.2, 2.2 }, 0.5, 0.25);
        check("pixel snapping respects non-uniform scale",
              same(snapped, Pt{ 5, 2.25 }));
        snapped = snapPointToPixelGrid(Pt{ 105.45, 202.95 }, 1.0, 1.0, 100.25, 200.75);
        check("pixel grid follows the viewer origin",
              same(snapped, Pt{ 105.25, 202.75 }));
        snapped = snapPointToGuides(square, 1, Pt{ 12, 0.6 }, 1.0, 1.0, 2.0);
        check("nearby horizontal guide keeps the edge horizontal",
              same(snapped, Pt{ 12, 0 }));
        snapped = snapPointToGuides(square, 1, Pt{ 9.4, 5 }, 1.0, 1.0, 2.0);
        check("nearby vertical guide keeps the edge vertical",
              same(snapped, Pt{ 10, 5 }));
        snapped = snapPointToGuides(square, 1, Pt{ 5.2, 5.2 }, 1.0, 1.0, 2.0);
        check("distant point only snaps to the pixel grid",
              same(snapped, Pt{ 5, 5 }));
        snapped = snapPointToGuides(square, 1, Pt{ 12, 12 }, 1.0, 1.0, 2.0);
        check("corner snap changes only one axis", same(snapped, Pt{ 10, 12 }));
        snapped = snapPointToGuides(square, 2, Pt{ 12, 12 }, 1.0, 1.0, 2.0);
        check("opposite corner also changes only one axis", same(snapped, Pt{ 12, 10 }));
        std::vector<Pt> offsetSquare = {
            { 0.25, 0.5 }, { 10.25, 0.5 }, { 10.25, 10.5 }, { 0.25, 10.5 }
        };
        snapped = snapPointToGuides(offsetSquare, 1, Pt{ 10.4, 5 }, 1.0, 1.0, 2.0);
        check("exact guide wins over the pixel-rounded axis",
              same(snapped, Pt{ 10.25, 5 }));
        std::vector<Pt> line = { { 0, 0 }, { 10, 0 } };
        snapped = snapPointToGuides(line, 1, Pt{ 12, 0.6 }, 1.0, 1.0, 2.0);
        check("two-point drag uses the available guide",
              same(snapped, Pt{ 12, 0 }));
        snapped = snapPointToPixelGrid(Pt{ 5.2, 2.2 }, 0.0, 1.0);
        check("invalid pixel scale leaves the point unchanged",
              same(snapped, Pt{ 5.2, 2.2 }));
    }

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
