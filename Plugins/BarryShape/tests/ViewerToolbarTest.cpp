// Standalone checks for the shared nine-control viewer toolbar.
#include <cmath>
#include <cstdio>
#include <cstring>
#include "../src/ViewerToolbar.h"
#include "../src/OverlayMath.h"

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
    check("five columns and two rows", kColumns == 5 && kRows == 2);
    check("nine controls", kButtonCount == 9);
    check("x pixel scale is retained", near(layout.unitX, 0.5));
    check("y pixel scale is retained", near(layout.unitY, 0.25));

    // At this scale cells are 48x9 canonical units and faces are 94x34
    // toolbar pixels. The second row is centered below the first.
    const Rect expectedTopLeft{100.0, 209.0, 147.0, 217.5};
    const Rect expectedBottomLeft{124.0, 200.0, 171.0, 208.5};
    check("RESIZE is on the upper-left", same(layout.buttons[0], expectedTopLeft));
    check("LABELS is on the lower row", same(layout.buttons[5], expectedBottomLeft));
    check("five top-row buttons share a row",
          near(layout.buttons[0].y0, layout.buttons[1].y0) &&
          near(layout.buttons[1].y0, layout.buttons[2].y0) &&
          near(layout.buttons[2].y0, layout.buttons[3].y0) &&
          near(layout.buttons[3].y0, layout.buttons[4].y0));
    check("four bottom-row buttons share a row",
          near(layout.buttons[5].y0, layout.buttons[6].y0) &&
          near(layout.buttons[6].y0, layout.buttons[7].y0) &&
          near(layout.buttons[7].y0, layout.buttons[8].y0));
    check("columns are 48 canonical units apart",
          near(layout.buttons[1].x0 - layout.buttons[0].x0, 48.0));
    check("rows are 9 canonical units apart",
          near(layout.buttons[0].y0 - layout.buttons[5].y0, 9.0));
    check("panel includes the complete grid",
          same(layout.panel, Rect{100.0, 200.0, 340.0, 218.0}));

    const char *expectedLabels[kButtonCount] = {
        "RESIZE", "CROP", "ADD PT", "EDGE", "LOCK", "GUIDES",
        "LABELS", "RESET", "CENTER"
    };
    bool labelsMatch = true;
    for (int i = 0; i < kButtonCount; ++i)
        labelsMatch = labelsMatch && std::strcmp(label(i), expectedLabels[i]) == 0;
    check("all nine labels and their order are preserved", labelsMatch);
    check("invalid label index is safe", std::strcmp(label(-1), "") == 0);
    check("invalid short label index is safe", std::strcmp(shortLabel(99), "") == 0);

    bool actionsMatch = true;
    for (int i = 0; i < kButtonCount; ++i)
        actionsMatch = actionsMatch && actionForButton(i) == static_cast<ToolbarAction>(i);
    check("every button has its real action", actionsMatch);
    check("first seven actions are toggles",
          isToggle(ActionResize) && isToggle(ActionCrop) && isToggle(ActionAddPoint) &&
          isToggle(ActionEdge) && isToggle(ActionLock) && isToggle(ActionGuides) &&
          isToggle(ActionLabels));
    check("reset and center are not toggles",
          !isToggle(ActionReset) && !isToggle(ActionCenter));
    check("invalid action is safe", actionForButton(-1) == ActionNone &&
          actionForButton(99) == ActionNone);

    // Hit-testing uses button faces, not the enclosing panel rectangle.
    check("button face is hit", buttonAt(layout, 110.0, 213.0) == 0);
    bool everyButtonHitsItself = true;
    for (int i = 0; i < kButtonCount; ++i) {
        const Rect &r = layout.buttons[i];
        everyButtonHitsItself = everyButtonHitsItself &&
            buttonAt(layout, (r.x0 + r.x1) * 0.5, (r.y0 + r.y1) * 0.5) == i;
    }
    check("every control hit rectangle maps to its action", everyButtonHitsItself);
    check("inter-button gap is not a button", buttonAt(layout, 147.5, 213.0) == -1);
    check("outside panel is not hit", !hit(layout, 99.0, 213.0));
    check("non-finite pointer is not hit", !hit(layout, NAN, 213.0));

    Layout compact;
    check("compact layout is valid",
          makeLayout(100.0, 200.0, 0.5, 0.25, 100.0, false, compact));
    check("compact layout uses narrow cells",
          near(compact.panel.x1 - compact.panel.x0, 90.0));
    check("compact layout retains all nine buttons", buttonAt(compact, 110.0, 213.0) == 0);

    // Controller size scales the controls but not the caller's chosen origin.
    Layout large;
    check("200 percent layout is valid",
          makeLayout(100.0, 200.0, 0.5, 0.25, 200.0, true, large));
    check("controller size scales x", near(large.unitX, 1.0));
    check("controller size scales y", near(large.unitY, 0.5));
    check("scaled grid is twice as wide",
          near(large.panel.x1 - large.panel.x0, 2.0 * (layout.panel.x1 - layout.panel.x0)));
    check("scaled panel keeps its origin", near(large.panel.x0, 100.0) && near(large.panel.y0, 200.0));

    // The overlay's pen calibration and zoom extrapolation keep the toolbar
    // at a fixed screen-space margin when the viewer pans or zooms.
    double originX = 0.0, originY = 0.0;
    check("initial viewport calibration is valid",
          viewOriginFromPen(150.0, 250.0, 100, 200, 0.5, 0.25, originX, originY));
    Layout anchored;
    check("viewer anchored layout is valid",
          makeLayout(originX + 8.0 * 0.5, originY + 8.0 * 0.25,
                     0.5, 0.25, 100.0, true, anchored));
    check("initial toolbar screen margin x",
          near((anchored.panel.x0 - originX) / 0.5, 8.0));
    check("initial toolbar screen margin y",
          near((anchored.panel.y0 - originY) / 0.25, 8.0));

    double pannedX = 0.0, pannedY = 0.0;
    check("panned viewport calibration is valid",
          viewOriginFromPen(130.0, 230.0, 100, 200, 0.5, 0.25, pannedX, pannedY));
    Layout panned;
    check("panned layout is valid",
          makeLayout(pannedX + 8.0 * 0.5, pannedY + 8.0 * 0.25,
                     0.5, 0.25, 100.0, true, panned));
    check("pan keeps toolbar screen margin x",
          near((panned.panel.x0 - pannedX) / 0.5, 8.0));
    check("pan keeps toolbar screen margin y",
          near((panned.panel.y0 - pannedY) / 0.25, 8.0));

    const double zoomedX = viewOriginAtScale(150.0, originX, 0.5, 1.0);
    const double zoomedY = viewOriginAtScale(250.0, originY, 0.25, 0.5);
    Layout zoomed;
    check("zoomed layout is valid",
          makeLayout(zoomedX + 8.0, zoomedY + 4.0, 1.0, 0.5, 100.0, true, zoomed));
    check("zoom keeps toolbar screen margin x", near(zoomed.panel.x0 - zoomedX, 8.0));
    check("zoom keeps toolbar screen margin y", near((zoomed.panel.y0 - zoomedY) / 0.5, 8.0));
    check("zoom keeps reference cell width",
          near((zoomed.buttons[1].x0 - zoomed.buttons[0].x0), 96.0));
    check("zoom keeps reference cell height",
          near(zoomed.buttons[0].y0 - zoomed.buttons[5].y0, 18.0));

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
