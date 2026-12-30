// Shared geometry and action mapping for the viewer toolbar.
// This header deliberately has no OpenFX or graphics dependency so the exact
// rectangles used for drawing can also be tested for hit-testing.
#pragma once
#include <algorithm>
#include <cmath>

namespace barry_toolbar {

constexpr int kColumns = 5;
constexpr int kRows = 1;
constexpr int kButtonCount = 5;
constexpr double kCellWidth = 96.0;
constexpr double kCompactCellWidth = 36.0;
constexpr double kCellHeight = 36.0;
constexpr double kFaceInset = 2.0;
constexpr double kMargin = 8.0;
constexpr double kBitmapTextScale = 1.7;

struct Rect {
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
};

struct Layout {
    Rect buttons[kButtonCount];
    Rect panel;
    double unitX = 1.0; // canonical units per toolbar pixel
    double unitY = 1.0;
    // Canonical units per screen pixel used to build this layout. Keeping
    // these with the rectangles prevents a stale viewer anchor from changing
    // the toolbar's size during a later zoom.
    double pixelScaleX = 1.0, pixelScaleY = 1.0;
    bool labels = true;
};

enum ToolbarAction {
    ActionNone = -1,
    ActionResize = 0,
    ActionCrop = 1,
    ActionAddPoint = 2,
    ActionEdge = 3,
    ActionGuides = 4
};

inline const char *label(int index)
{
    static const char *names[kButtonCount] = {
        "RESIZE", "CROP", "ADD PT", "EDGE", "GUIDES"
    };
    return index >= 0 && index < kButtonCount ? names[index] : "";
}

inline const char *shortLabel(int index)
{
    static const char *names[kButtonCount] = {
        "R", "C", "+", "E", "G"
    };
    return index >= 0 && index < kButtonCount ? names[index] : "";
}

inline ToolbarAction actionForButton(int index)
{
    return index >= 0 && index < kButtonCount
        ? static_cast<ToolbarAction>(index) : ActionNone;
}

inline bool isToggle(ToolbarAction action)
{
    return action >= ActionResize && action <= ActionGuides;
}

inline bool contains(const Rect &r, double x, double y)
{
    return std::isfinite(x) && std::isfinite(y) &&
           std::isfinite(r.x0) && std::isfinite(r.y0) &&
           std::isfinite(r.x1) && std::isfinite(r.y1) &&
           x >= r.x0 && x <= r.x1 && y >= r.y0 && y <= r.y1;
}

// Build the same rectangles for drawing and pointer hit-testing. The caller
// supplies the canonical bottom-left origin of the toolbar panel. PixelScale
// is the number of canonical units in one screen pixel; sizePercent retains
// the Inspector's 50..200% controller sizing behavior.
inline bool makeLayout(double panelX, double panelY,
                       double pixelScaleX, double pixelScaleY,
                       double sizePercent, bool showLabels, Layout &out)
{
    if (!std::isfinite(panelX) || !std::isfinite(panelY) ||
        !std::isfinite(pixelScaleX) || !std::isfinite(pixelScaleY) ||
        !std::isfinite(sizePercent) || pixelScaleX <= 0.0 || pixelScaleY <= 0.0 ||
        sizePercent <= 0.0)
        return false;

    const double size = std::max(50.0, std::min(200.0, sizePercent)) / 100.0;
    const double unitX = pixelScaleX * size;
    const double unitY = pixelScaleY * size;
    if (!std::isfinite(unitX) || !std::isfinite(unitY) || unitX <= 0.0 || unitY <= 0.0)
        return false;

    const double cellWidth = showLabels ? kCellWidth : kCompactCellWidth;
    const double strideX = cellWidth * unitX;
    const double strideY = kCellHeight * unitY;
    const double faceWidth = (cellWidth - kFaceInset) * unitX;
    const double faceHeight = (kCellHeight - kFaceInset) * unitY;
    const double panelWidth = kColumns * strideX;
    const double panelHeight = kRows * strideY;
    const double x = panelX;
    const double y = panelY;

    out.unitX = unitX;
    out.unitY = unitY;
    out.pixelScaleX = pixelScaleX;
    out.pixelScaleY = pixelScaleY;
    out.labels = showLabels;
    out.panel = Rect{x, y, x + panelWidth, y + panelHeight};
    for (int i = 0; i < kButtonCount; ++i) {
        const int row = i / kColumns;
        const int col = i % kColumns;
        const double bx = x + col * strideX;
        // Row zero is the upper row in display space. With one row this is
        // simply the panel's bottom edge, and the face stays inside it.
        const double by = y + (kRows - 1 - row) * strideY;
        out.buttons[i] = Rect{bx, by, bx + faceWidth, by + faceHeight};
    }
    return std::isfinite(out.panel.x0) && std::isfinite(out.panel.y0) &&
           std::isfinite(out.panel.x1) && std::isfinite(out.panel.y1);
}

// Convert a canonical viewer layout to the actual top-left window coordinates
// used by Win32 cursor input. The scale is stored in the layout itself, so the
// drawing and hit-test paths cannot accidentally use different zoom scales.
inline bool makeViewerScreenLayout(const Layout &canonical,
                                   double originX, double originY,
                                   int viewportHeight, Layout &out)
{
    const double scaleX = canonical.pixelScaleX;
    const double scaleY = canonical.pixelScaleY;
    if (!std::isfinite(originX) || !std::isfinite(originY) ||
        !std::isfinite(scaleX) || !std::isfinite(scaleY) ||
        scaleX <= 0.0 || scaleY <= 0.0 || viewportHeight <= 0)
        return false;

    const auto convert = [&](const Rect &r, Rect &converted) {
        const double x0 = (r.x0 - originX) / scaleX;
        const double x1 = (r.x1 - originX) / scaleX;
        const double y0 = (r.y0 - originY) / scaleY;
        const double y1 = (r.y1 - originY) / scaleY;
        converted = Rect{x0, viewportHeight - 1.0 - y1, x1, viewportHeight - 1.0 - y0};
        return std::isfinite(converted.x0) && std::isfinite(converted.y0) &&
               std::isfinite(converted.x1) && std::isfinite(converted.y1);
    };

    out = canonical;
    out.unitX = 1.0;
    out.unitY = 1.0;
    out.pixelScaleX = 1.0;
    out.pixelScaleY = 1.0;
    if (!convert(canonical.panel, out.panel))
        return false;
    for (int i = 0; i < kButtonCount; ++i) {
        if (!convert(canonical.buttons[i], out.buttons[i]))
            return false;
    }
    return true;
}

inline int buttonAt(const Layout &layout, double x, double y)
{
    for (int i = 0; i < kButtonCount; ++i) {
        if (contains(layout.buttons[i], x, y))
            return i;
    }
    return -1;
}

inline bool hit(const Layout &layout, double x, double y)
{
    return buttonAt(layout, x, y) >= 0;
}

} // namespace barry_toolbar
