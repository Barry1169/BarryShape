// Standalone checks for the shared five-control viewer toolbar.
#include <cmath>
#include <cstdio>
#include <cstring>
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
    return std::fabs(a - b) < 1e-9;
}

static bool same(const barry_toolbar::Rect &a, const barry_toolbar::Rect &b)
{
    return near(a.x0, b.x0) && near(a.y0, b.y0) &&
           near(a.x1, b.x1) && near(a.y1, b.y1);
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
    check("layout carries its pixel scale",
          near(layout.pixelScaleX, 0.5) && near(layout.pixelScaleY, 0.25));

    // At this scale cells are 48x9 canonical units and faces are 47x8.5.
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

    // Hit-testing uses button faces, not the enclosing panel rectangle.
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

    // Controller size scales the controls but not the caller's chosen origin.
    Layout large;
    check("200 percent layout is valid",
          makeLayout(100.0, 200.0, 0.5, 0.25, 200.0, true, large));
    check("controller size scales x", near(large.unitX, 1.0));
    check("controller size scales y", near(large.unitY, 0.5));
    check("scaled row is twice as wide",
          near(large.panel.x1 - large.panel.x0, 2.0 * (layout.panel.x1 - layout.panel.x0)));
    check("scaled panel keeps its origin", near(large.panel.x0, 100.0) && near(large.panel.y0, 200.0));

    // Viewer mode keeps a canonical drawing layout and an exact top-left
    // window-space copy for the real Windows cursor.
    const double originX = 40.0, originY = 60.0;
    const double viewerPsX = 0.5, viewerPsY = 0.25;
    const int viewerHeight = 600;
    Layout viewerCanonical;
    check("viewer canonical layout is valid",
          makeLayout(originX + kMargin * viewerPsX, originY + kMargin * viewerPsY,
                     viewerPsX, viewerPsY, 100.0, true, viewerCanonical));
    Layout viewerScreen;
    check("viewer screen layout is valid",
          makeViewerScreenLayout(viewerCanonical, originX, originY, viewerHeight, viewerScreen));
    check("viewer screen keeps left margin", near(viewerScreen.panel.x0, kMargin));
    check("viewer screen keeps bottom margin",
          near(viewerHeight - 1.0 - viewerScreen.panel.y1, kMargin));
    check("viewer screen has finite panel bounds",
          std::isfinite(viewerScreen.panel.x0) && std::isfinite(viewerScreen.panel.y0) &&
          std::isfinite(viewerScreen.panel.x1) && std::isfinite(viewerScreen.panel.y1));
    check("viewer screen first control hit rectangle",
          buttonAt(viewerScreen,
                   (viewerScreen.buttons[0].x0 + viewerScreen.buttons[0].x1) * 0.5,
                   (viewerScreen.buttons[0].y0 + viewerScreen.buttons[0].y1) * 0.5) == 0);
    check("viewer screen last control hit rectangle",
          buttonAt(viewerScreen,
                   (viewerScreen.buttons[4].x0 + viewerScreen.buttons[4].x1) * 0.5,
                   (viewerScreen.buttons[4].y0 + viewerScreen.buttons[4].y1) * 0.5) == 4);
    bool everyScreenButtonHitsItself = true;
    for (int i = 0; i < kButtonCount; ++i) {
        const Rect &r = viewerScreen.buttons[i];
        everyScreenButtonHitsItself = everyScreenButtonHitsItself &&
            buttonAt(viewerScreen, (r.x0 + r.x1) * 0.5, (r.y0 + r.y1) * 0.5) == i;
    }
    check("every screen control maps to its action", everyScreenButtonHitsItself);

    // Changing the canonical viewer origin must not change the pinned screen
    // layout: this is the screen-fixed part of the viewer-bottom-left contract.
    const double otherOriginX = -175.0, otherOriginY = 320.0;
    Layout otherCanonical, otherScreen;
    check("second viewer canonical layout is valid",
          makeLayout(otherOriginX + kMargin * viewerPsX,
                     otherOriginY + kMargin * viewerPsY,
                     viewerPsX, viewerPsY, 100.0, true, otherCanonical));
    check("second viewer screen layout is valid",
          makeViewerScreenLayout(otherCanonical, otherOriginX, otherOriginY,
                                 viewerHeight, otherScreen));
    bool samePinnedScreenLayout = same(otherScreen.panel, viewerScreen.panel);
    for (int i = 0; i < kButtonCount; ++i)
        samePinnedScreenLayout = samePinnedScreenLayout &&
            same(otherScreen.buttons[i], viewerScreen.buttons[i]);
    check("viewer pinning is independent of canonical origin", samePinnedScreenLayout);

    // A zoom changes canonical units, but not the screen-space control size.
    Layout viewerZoomed;
    check("zoomed viewer canonical layout is valid",
          makeLayout(originX + kMargin * 1.0, originY + kMargin * 0.5,
                     1.0, 0.5, 100.0, true, viewerZoomed));
    Layout viewerZoomedScreen;
    check("zoomed viewer screen layout is valid",
          makeViewerScreenLayout(viewerZoomed, originX, originY, viewerHeight, viewerZoomedScreen));
    bool zoomKeepsScreenLayout = same(viewerZoomedScreen.panel, viewerScreen.panel);
    for (int i = 0; i < kButtonCount; ++i)
        zoomKeepsScreenLayout = zoomKeepsScreenLayout &&
            same(viewerZoomedScreen.buttons[i], viewerScreen.buttons[i]);
    check("zoom keeps the toolbar screen-fixed", zoomKeepsScreenLayout);
    check("zoom keeps reference cell width",
          near(viewerZoomedScreen.buttons[1].x0 - viewerZoomedScreen.buttons[0].x0, 96.0));

    Layout invalid;
    check("zero x scale is rejected",
          !makeLayout(0.0, 0.0, 0.0, 1.0, 100.0, true, invalid));
    check("negative y scale is rejected",
          !makeLayout(0.0, 0.0, 1.0, -1.0, 100.0, true, invalid));
    check("NaN size is rejected",
          !makeLayout(0.0, 0.0, 1.0, 1.0, NAN, true, invalid));
    check("non-finite origin is rejected",
          !makeLayout(NAN, 0.0, 1.0, 1.0, 100.0, true, invalid));

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
