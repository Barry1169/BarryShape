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
        const double by = y + (kRows - 1 - row) * strideY;
        out.buttons[i] = Rect{bx, by, bx + faceWidth, by + faceHeight};
    }
    if (!std::isfinite(out.panel.x0) || !std::isfinite(out.panel.y0) ||
        !std::isfinite(out.panel.x1) || !std::isfinite(out.panel.y1))
        return false;
    for (int i = 0; i < kButtonCount; ++i) {
        const Rect &r = out.buttons[i];
        if (!std::isfinite(r.x0) || !std::isfinite(r.y0) ||
            !std::isfinite(r.x1) || !std::isfinite(r.y1))
            return false;
    }
    return true;
}

inline bool layoutMatchesScale(const Layout &layout, double pixelScaleX, double pixelScaleY)
{
    if (!std::isfinite(pixelScaleX) || !std::isfinite(pixelScaleY) ||
        pixelScaleX <= 0.0 || pixelScaleY <= 0.0)
        return false;
    const double toleranceX = 1e-12 + 1e-6 * std::fabs(pixelScaleX);
    const double toleranceY = 1e-12 + 1e-6 * std::fabs(pixelScaleY);
    return std::fabs(layout.pixelScaleX - pixelScaleX) <= toleranceX &&
           std::fabs(layout.pixelScaleY - pixelScaleY) <= toleranceY;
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
