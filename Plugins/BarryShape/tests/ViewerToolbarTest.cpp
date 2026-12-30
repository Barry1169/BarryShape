// Standalone checks for the shared five-control viewer toolbar and its
// OpenGL-viewport anchoring. No Resolve or graphics context is required.
#include <cmath>
#include <cstdio>
#include <cstring>
#include "../src/OverlayMath.h"
#include "../src/ViewerToolbar.h"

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
    return std::fabs(a - b) < 1e-8;
}

static bool same(const barry_toolbar::Rect &a, const barry_toolbar::Rect &b)
{
    return near(a.x0, b.x0) && near(a.y0, b.y0) &&
           near(a.x1, b.x1) && near(a.y1, b.y1);
}

static ViewerProjection projectionFor(double originX, double originY,
                                      double pixelsPerUnitX, double pixelsPerUnitY,
                                      const int viewport[4], double density = 1.0)
{
    double model[16] = {};
    double projection[16] = {};
    for (int i = 0; i < 4; ++i)
        model[i * 4 + i] = 1.0;
    projection[0] = 2.0 * pixelsPerUnitX / viewport[2];
    projection[5] = 2.0 * pixelsPerUnitY / viewport[3];
    projection[12] = -1.0 - 2.0 * originX * pixelsPerUnitX / viewport[2];
    projection[13] = -1.0 - 2.0 * originY * pixelsPerUnitY / viewport[3];
    projection[15] = 1.0;
    ViewerProjection result;
    check("test projection is valid",
          viewerProjectionFromGl(model, projection, viewport, result));
    // GL viewport pixels are `density` times OFX logical screen pixels.
    result.reportedScaleX = result.pixelScaleX * density;
    result.reportedScaleY = result.pixelScaleY * density;
    return result;
}

static barry_toolbar::Layout layoutFor(const ViewerProjection &projection)
{
    barry_toolbar::Layout result;
    check("viewport layout is valid",
          barry_toolbar::makeLayout(
              projection.originX + barry_toolbar::kMargin * projection.pixelScaleX,
              projection.originY + barry_toolbar::kMargin * projection.pixelScaleY,
              projection.pixelScaleX, projection.pixelScaleY,
              100.0, true, result));
    return result;
}

int main()
{
    using namespace barry_toolbar;

    Layout layout;
    check("default layout is valid",
          makeLayout(100.0, 200.0, 0.5, 0.25, 100.0, true, layout));
    check("five columns and one row", kColumns == 5 && kRows == 1);
    check("five controls", kButtonCount == 5);
    check("x pixel scale is retained", near(layout.unitX, 0.5));
    check("y pixel scale is retained", near(layout.unitY, 0.25));

    const Rect expectedLeft{100.0, 200.0, 147.0, 208.5};
    const Rect expectedRight{292.0, 200.0, 339.0, 208.5};
    check("RESIZE is on the left", same(layout.buttons[0], expectedLeft));
    check("GUIDES is on the right", same(layout.buttons[4], expectedRight));
    bool oneRow = true;
    for (int i = 1; i < kButtonCount; ++i)
        oneRow = oneRow && near(layout.buttons[i].y0, layout.buttons[0].y0) &&
                         near(layout.buttons[i].y1, layout.buttons[0].y1);
    check("all five controls share one row", oneRow);
    check("columns are 48 canonical units apart",
          near(layout.buttons[1].x0 - layout.buttons[0].x0, 48.0));
    check("panel includes the complete row",
          same(layout.panel, Rect{100.0, 200.0, 340.0, 209.0}));

    const char *expectedLabels[kButtonCount] = {
        "RESIZE", "CROP", "ADD PT", "EDGE", "GUIDES"
    };
    bool labelsMatch = true;
    for (int i = 0; i < kButtonCount; ++i)
        labelsMatch = labelsMatch && std::strcmp(label(i), expectedLabels[i]) == 0;
    check("five labels and their order are preserved", labelsMatch);
    check("removed controls are not buttons",
          std::strcmp(label(5), "") == 0 && std::strcmp(label(8), "") == 0);
    check("invalid label index is safe", std::strcmp(label(-1), "") == 0);
    check("invalid short label index is safe", std::strcmp(shortLabel(99), "") == 0);

    bool actionsMatch = true;
    for (int i = 0; i < kButtonCount; ++i)
        actionsMatch = actionsMatch && actionForButton(i) == static_cast<ToolbarAction>(i);
    check("every button has its real action", actionsMatch);
    check("all five actions are toggles",
          isToggle(ActionResize) && isToggle(ActionCrop) && isToggle(ActionAddPoint) &&
          isToggle(ActionEdge) && isToggle(ActionGuides));
    check("invalid action is safe", actionForButton(-1) == ActionNone &&
          actionForButton(5) == ActionNone && actionForButton(99) == ActionNone);

    check("button face is hit", buttonAt(layout, 110.0, 204.0) == 0);
    bool everyButtonHitsItself = true;
    for (int i = 0; i < kButtonCount; ++i) {
        const Rect &r = layout.buttons[i];
        everyButtonHitsItself = everyButtonHitsItself &&
            buttonAt(layout, (r.x0 + r.x1) * 0.5, (r.y0 + r.y1) * 0.5) == i;
    }
    check("every control hit rectangle maps to its action", everyButtonHitsItself);
    check("inter-button gap is not a button", buttonAt(layout, 147.5, 204.0) == -1);
    check("outside panel is not hit", !hit(layout, 99.0, 204.0));
    check("non-finite pointer is not hit", !hit(layout, NAN, 204.0));

    Layout compact;
    check("compact layout is valid",
          makeLayout(100.0, 200.0, 0.5, 0.25, 100.0, false, compact));
    check("compact layout uses narrow cells",
          near(compact.panel.x1 - compact.panel.x0, 90.0));
    check("compact layout retains all five buttons", buttonAt(compact, 110.0, 204.0) == 0);

    Layout large;
    check("200 percent layout is valid",
          makeLayout(100.0, 200.0, 0.5, 0.25, 200.0, true, large));
    check("controller size scales x", near(large.unitX, 1.0));
    check("controller size scales y", near(large.unitY, 0.5));
    check("scaled row is twice as wide",
          near(large.panel.x1 - large.panel.x0, 2.0 * (layout.panel.x1 - layout.panel.x0)));
    check("scaled panel keeps its origin", near(large.panel.x0, 100.0) && near(large.panel.y0, 200.0));

    // Simulate a viewer pan and wheel zoom through the actual GL projection.
    // The toolbar must remain at viewport bottom-left + 8 pixels and retain
    // its screen size, while its canonical rectangles change with the view.
    const int viewport[4] = { 12, 20, 800, 600 };
    const ViewerProjection first = projectionFor(100.0, 200.0, 2.0, 3.0, viewport);
    const Layout firstLayout = layoutFor(first);
    double panelViewportX = 0.0, panelViewportY = 0.0;
    check("first panel origin maps to viewport",
          viewerProjectionToViewport(first, firstLayout.panel.x0, firstLayout.panel.y0,
                                     panelViewportX, panelViewportY));
    check("first panel is eight pixels from viewer left", near(panelViewportX, 20.0));
    check("first panel is eight pixels from viewer bottom", near(panelViewportY, 28.0));
    check("first panel has constant screen width",
          near((firstLayout.panel.x1 - firstLayout.panel.x0) / first.pixelScaleX, 480.0));
    check("first panel has constant screen height",
          near((firstLayout.panel.y1 - firstLayout.panel.y0) / first.pixelScaleY, 36.0));

    const ViewerProjection zoomed = projectionFor(-50.0, 75.0, 4.0, 1.5, viewport);
    const Layout zoomedLayout = layoutFor(zoomed);
    double zoomedViewportX = 0.0, zoomedViewportY = 0.0;
    check("zoomed panel origin maps to viewport",
          viewerProjectionToViewport(zoomed, zoomedLayout.panel.x0, zoomedLayout.panel.y0,
                                     zoomedViewportX, zoomedViewportY));
    check("zoom and pan keep panel left edge", near(zoomedViewportX, panelViewportX));
    check("zoom and pan keep panel bottom edge", near(zoomedViewportY, panelViewportY));
    check("zoom keeps panel screen width",
          near((zoomedLayout.panel.x1 - zoomedLayout.panel.x0) / zoomed.pixelScaleX, 480.0));
    check("zoom keeps panel screen height",
          near((zoomedLayout.panel.y1 - zoomedLayout.panel.y0) / zoomed.pixelScaleY, 36.0));
    check("zoom changes canonical cell width",
          !near(zoomedLayout.buttons[1].x0 - zoomedLayout.buttons[0].x0,
                firstLayout.buttons[1].x0 - firstLayout.buttons[0].x0));
    bool zoomedHits = true;
    for (int i = 0; i < kButtonCount; ++i) {
        const Rect &r = zoomedLayout.buttons[i];
        zoomedHits = zoomedHits && buttonAt(zoomedLayout,
            (r.x0 + r.x1) * 0.5, (r.y0 + r.y1) * 0.5) == i;
    }
    check("zoomed drawing rectangles and hits agree", zoomedHits);

    // BarryBgRemover treats the GL-derived scale as authoritative, even if
    // Resolve reports a different HiDPI PixelScale. The toolbar therefore keeps
    // the same GL-viewport size and an eight-viewport-pixel margin.
    const ViewerProjection hidpi = projectionFor(100.0, 200.0, 2.0, 3.0, viewport, 2.0);
    const Layout hidpiLayout = layoutFor(hidpi);
    double hidpiViewportX = 0.0, hidpiViewportY = 0.0;
    check("GL scale is used instead of reported scale",
          near(hidpiLayout.unitX, hidpi.pixelScaleX) && near(hidpiLayout.unitY, hidpi.pixelScaleY));
    check("HiDPI panel retains GL screen width",
          near((hidpiLayout.panel.x1 - hidpiLayout.panel.x0) / hidpi.pixelScaleX, 480.0));
    check("HiDPI panel retains GL screen height",
          near((hidpiLayout.panel.y1 - hidpiLayout.panel.y0) / hidpi.pixelScaleY, 36.0));
    check("HiDPI margin maps to eight viewport pixels",
          viewerProjectionToViewport(hidpi, hidpiLayout.panel.x0, hidpiLayout.panel.y0,
                                     hidpiViewportX, hidpiViewportY) &&
          near(hidpiViewportX, 20.0) && near(hidpiViewportY, 28.0));

    Layout invalid;
    check("zero x scale is rejected",
          !makeLayout(0.0, 0.0, 0.0, 1.0, 100.0, true, invalid));
    check("negative y scale is rejected",
          !makeLayout(0.0, 0.0, 1.0, -1.0, 100.0, true, invalid));
    check("NaN size is rejected",
          !makeLayout(0.0, 0.0, 1.0, 1.0, NAN, true, invalid));
    check("non-finite origin is rejected",
          !makeLayout(NAN, 0.0, 1.0, 1.0, 100.0, true, invalid));
    check("cached layout accepts its own high-zoom scale",
          layoutMatchesScale(layout, 0.5, 0.25));
    check("cached layout rejects a changed high-zoom scale",
          !layoutMatchesScale(layout, 1.0, 0.25));
    Layout tiny;
    check("tiny scale layout is valid",
          makeLayout(0.0, 0.0, 1e-8, 2e-8, 100.0, true, tiny));
    check("tiny scale cache match is relative",
          layoutMatchesScale(tiny, 1e-8, 2e-8));
    check("tiny scale cache change is rejected",
          !layoutMatchesScale(tiny, 2e-8, 2e-8));

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
