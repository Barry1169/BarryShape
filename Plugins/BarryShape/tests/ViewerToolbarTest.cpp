// Standalone checks for the shared nine-control viewer toolbar.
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

    // Resolve-safe default: the panel origin is the canonical image's
    // bottom-left plus a screen-pixel margin. It never depends on pen or
    // viewport calibration, while PixelScale keeps the controls screen-sized.
    const double imagePsX = 0.5, imagePsY = 0.25;
    Layout imageAnchored;
    check("image anchored layout is valid",
          makeLayout(kMargin * imagePsX, kMargin * imagePsY,
                     imagePsX, imagePsY, 100.0, true, imageAnchored));
    check("image anchor keeps x margin", near(imageAnchored.panel.x0, kMargin * imagePsX));
    check("image anchor keeps y margin", near(imageAnchored.panel.y0, kMargin * imagePsY));
    check("image anchor has finite panel bounds",
          std::isfinite(imageAnchored.panel.x0) && std::isfinite(imageAnchored.panel.y0) &&
          std::isfinite(imageAnchored.panel.x1) && std::isfinite(imageAnchored.panel.y1));
    check("image anchor first control hit rectangle",
          buttonAt(imageAnchored,
                   (imageAnchored.buttons[0].x0 + imageAnchored.buttons[0].x1) * 0.5,
                   (imageAnchored.buttons[0].y0 + imageAnchored.buttons[0].y1) * 0.5) == 0);
    check("image anchor last control hit rectangle",
          buttonAt(imageAnchored,
                   (imageAnchored.buttons[8].x0 + imageAnchored.buttons[8].x1) * 0.5,
                   (imageAnchored.buttons[8].y0 + imageAnchored.buttons[8].y1) * 0.5) == 8);

    Layout imageZoomed;
    check("zoomed image anchored layout is valid",
          makeLayout(kMargin * 1.0, kMargin * 0.5, 1.0, 0.5, 100.0, true, imageZoomed));
    check("zoom keeps image x margin", near(imageZoomed.panel.x0, kMargin));
    check("zoom keeps image y margin", near(imageZoomed.panel.y0, kMargin * 0.5));
    check("zoom keeps reference cell width",
          near(imageZoomed.buttons[1].x0 - imageZoomed.buttons[0].x0, 96.0));
    check("zoom keeps reference cell height",
          near(imageZoomed.buttons[0].y0 - imageZoomed.buttons[5].y0, 18.0));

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
