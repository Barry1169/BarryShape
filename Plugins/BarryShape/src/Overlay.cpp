// Overlay.cpp
// Only the keyboard-modifier checks (Alt-delete, Ctrl edge drag, Shift locks) are Windows-specific; the rest
// is plain OFX, so the plugin also builds on Linux/macOS hosts.
#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#endif
#include "Overlay.h"
#include "ShapeData.h"
#include "Inspector.h"
#include "Geometry.h"
#include "Rounding.h"
#include "Morph.h"
#if !defined(_WIN32)
#define VK_CONTROL 0
#define VK_SHIFT 0
#define VK_MENU 0
#endif
#include <cstdio>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Overlay state. Refreshed at the start of every Draw and PenDown.
// (Shared by all instances for now. A per-instance version comes in a later step.)
// ---------------------------------------------------------------------------
static int  gDragIndex = -1;                  // point being dragged, -1 = none
static std::vector<int> gSlots;               // gSlots[i] = slot number of gPoints[i]
static bool gSlotMode = false;
static std::vector<OfxPointD> gPoints;        // control points, canonical pixels (before transform)

static double gOffX = 0.0, gOffY = 0.0;                   // shape offset, canonical units
static double gOffXPct = 0.0, gOffYPct = 0.0;             // shape offset, Inspector percent values
static double gScaleX = 1.0, gScaleY = 1.0;               // Scale x Width / Scale x Height
static double gWidthPct = 100.0, gHeightPct = 100.0;      // Width / Height slider values (percent)
static double gCenX = 0.0, gCenY = 0.0;                   // frame center the transform scales around
static double gFrameExt[2] = { 0.0, 0.0 };                // frame size, canonical units (0 = unknown)
static double gRotCos = 1.0, gRotSin = 0.0;               // shape rotation
static double gRotDeg = 0.0;                              // shape rotation, degrees (for the rotate drag)
static bool   gEdgeEditMode = false;                      // "Edge edit mode" Inspector checkbox
static bool   gShowHandles = true;                        // bounding-box guides in the viewer
static bool   gLockProp = false;                          // corner drags keep proportions
static bool   gControllerLabels = true;                   // names written on the viewer buttons
static double gControllerSize = 100.0;                    // button bar size, percent
static int    gControllerPos = 0;                         // 0 bottom-left of viewer, 1 below shape, 2 above shape
static double gControllerOpacity = 90.0;                  // button bar opacity, percent
static bool   gViewOriginValid = false;                   // viewer corner learned at current zoom?
static double gViewOriginX = 0.0, gViewOriginY = 0.0;     // canonical coords of the viewer viewport's (0,0)
static double gViewOriginPsX = 0.0, gViewOriginPsY = 0.0; // PixelScale when it was learned (zoom check)

// What a drag grabbed (set on PenDown, used on PenMotion until PenUp).
enum DragMode { DM_None, DM_Point, DM_Edge, DM_Move, DM_Resize, DM_Rotate };
static DragMode gDragMode = DM_None;
static int    gDragEdge = -1;                              // segment index for DM_Edge (point i -> next point)
static OfxPointD gDragStartShape = { 0.0, 0.0 };           // PenDown position, shape space
static OfxPointD gDragStartRaw = { 0.0, 0.0 };             // PenDown position, display space (raw pen)
static std::vector<OfxPointD> gDragStartPoints;            // all points at PenDown, shape space
static double gDragOffXPct0 = 0.0, gDragOffYPct0 = 0.0;    // offset params at PenDown
static double gDragWidthPct0 = 100.0, gDragHeightPct0 = 100.0;
static double gDragScaleX0 = 1.0, gDragScaleY0 = 1.0;      // total x/y scale at PenDown
static OfxPointD gDragHandlePt = { 0.0, 0.0 };             // resize handle grabbed, shape space
static OfxPointD gDragOppPt = { 0.0, 0.0 };                // opposite handle, shape space (stays fixed)
static bool   gDragMoveX = false, gDragMoveY = false;      // resize axes for DM_Resize
static double gDragRotDeg0 = 0.0;                          // shapeRotation at PenDown (DM_Rotate)
static OfxPointD gDragCenterDisp = { 0.0, 0.0 };           // rotation pivot on screen (frame centre, display space)

// Keyboard modifiers. Windows-only on purpose (Alt-delete, Ctrl edge drag,
// Shift-proportional resize); elsewhere they simply read as not held.
static bool keyHeldWin(int vk)
{
#if defined(_WIN32)
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
#else
    (void) vk;
    return false;
#endif
}
static bool ctrlHeld()  { return keyHeldWin(VK_CONTROL); }
static bool shiftHeld() { return keyHeldWin(VK_SHIFT); }

// Shape space -> display space (what is on screen): scale about the frame
// center, rotate, then offset. The exact inverse of displayToShape below,
// and the same transform Render and the Draw guard apply.
static OfxPointD shapeToDisplay(const OfxPointD &p)
{
    double dx = (p.x - gCenX) * gScaleX;
    double dy = (p.y - gCenY) * gScaleY;
    return OfxPointD{ gCenX + dx * gRotCos - dy * gRotSin + gOffX,
                      gCenY + dx * gRotSin + dy * gRotCos + gOffY };
}

// Display space (raw pen position) -> shape space, with explicit scales.
// The Scaled variant exists for drags: a Draw between PenDown and PenMotion
// reloads the transform globals, and a drag that itself writes the Width/
// Height sliders would otherwise change the meaning of "shape space"
// mid-drag and compound (feedback loop). Drags convert with the scales
// captured at PenDown (gDragScaleX0/Y0) instead.
static OfxPointD displayToShapeScaled(const OfxPointD &d, double sx, double sy)
{
    double qx = d.x - gOffX - gCenX;
    double qy = d.y - gOffY - gCenY;
    double rx = qx * gRotCos + qy * gRotSin;
    double ry = -qx * gRotSin + qy * gRotCos;
    double ax = (sx != 0.0) ? sx : 1.0;
    double ay = (sy != 0.0) ? sy : 1.0;
    return OfxPointD{ gCenX + rx / ax, gCenY + ry / ay };
}
static OfxPointD displayToShape(const OfxPointD &d)
{
    return displayToShapeScaled(d, gScaleX, gScaleY);
}

struct BBox { double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0; bool valid = false; };
static BBox bboxOf(const std::vector<OfxPointD> &pts)
{
    BBox b;
    if (pts.empty())
        return b;
    b.x0 = b.x1 = pts[0].x;
    b.y0 = b.y1 = pts[0].y;
    for (const OfxPointD &p : pts) {
        b.x0 = std::min(b.x0, p.x); b.x1 = std::max(b.x1, p.x);
        b.y0 = std::min(b.y0, p.y); b.y1 = std::max(b.y1, p.y);
    }
    b.valid = true;
    return b;
}

// Rotation handle position (display space): a short stem above the
// top-middle box handle, pointing away from the box centre - like the
// rotate handle on Resolve's own transform controller.
static OfxPointD rotationHandleDisplay(const OfxPointD &centerDisp, const OfxPointD &topMidDisp, double avgPs)
{
    double dx = topMidDisp.x - centerDisp.x;
    double dy = topMidDisp.y - centerDisp.y;
    double len = std::sqrt(dx * dx + dy * dy);
    double ux = 0.0, uy = 1.0;
    if (len > 1e-9) { ux = dx / len; uy = dy / len; }
    double stem = 30.0 * avgPs;
    return OfxPointD{ topMidDisp.x + ux * stem, topMidDisp.y + uy * stem };
}

// Snapshot everything a drag needs. Called on PenDown when a resize/move/
// edge drag starts; PenMotion then works purely from this snapshot (plus
// the untouched transform globals from loadPolygonParam), never reloading.
static void beginDrag(DragMode mode, const OfxPointD &shapePen, const OfxPointD &rawPen)
{
    gDragMode = mode;
    gDragStartShape = shapePen;
    gDragStartRaw = rawPen;
    gDragStartPoints = gPoints;
    gDragOffXPct0 = gOffXPct;
    gDragOffYPct0 = gOffYPct;
    gDragWidthPct0 = gWidthPct;
    gDragHeightPct0 = gHeightPct;
    gDragScaleX0 = gScaleX;
    gDragScaleY0 = gScaleY;
}
static void endDrag()
{
    gDragMode = DM_None;
    gDragIndex = -1;
    gDragEdge = -1;
}

// Set one double parameter (key at `time` when it already has keyframes,
// otherwise a single constant - the same rule writeSlotPoint uses).
// The caller wraps multiple writes in one paramEditBegin/End group.
static void setDoubleParamValue(OfxParamSetHandle ps, const char *name, double time, double v)
{
    OfxParamHandle h = nullptr;
    if (!ps || gParamHost->paramGetHandle(ps, name, &h, nullptr) != kOfxStatOK || !h)
        return;
    unsigned int nKeys = 0;
    gParamHost->paramGetNumKeys(h, &nKeys);
    if (nKeys > 0)
        gParamHost->paramSetValueAtTime(h, time, v);
    else
        gParamHost->paramSetValue(h, v);
}

// Write one point slot directly (fractions of the frame, using the frame
// size captured by loadPolygonParam). writeSlotPoint opens its own edit
// group per call, so multi-point drags (edge move, box resize) use this
// inside ONE group instead of nesting groups. Caller still calls
// setShapeKindCustom(paramSet) inside the group.
static void writePointRaw(OfxParamSetHandle ps, double t, int slot, const OfxPointD &p)
{
    if (!ps || slot < 0 || slot >= kMaxPts || gFrameExt[0] <= 0.0 || gFrameExt[1] <= 0.0)
        return;
    char nm[16];
    snprintf(nm, sizeof(nm), "pt%d", slot);
    OfxParamHandle ph = nullptr;
    if (gParamHost->paramGetHandle(ps, nm, &ph, nullptr) != kOfxStatOK || !ph)
        return;
    unsigned int nk = 0;
    gParamHost->paramGetNumKeys(ph, &nk);
    if (nk > 0)
        gParamHost->paramSetValueAtTime(ph, t, p.x / gFrameExt[0], p.y / gFrameExt[1]);
    else
        gParamHost->paramSetValue(ph, p.x / gFrameExt[0], p.y / gFrameExt[1]);
}

// Draw one small square handle (line loop) centered on a display position.
static void drawSquareHandle(OfxDrawContextHandle ctx, const OfxPointD &c, double half)
{
    OfxPointD sq[4] = { { c.x - half, c.y - half }, { c.x + half, c.y - half },
                        { c.x + half, c.y + half }, { c.x - half, c.y + half } };
    gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, sq, 4);
}

// Set one boolean parameter (key at `time` when it already has keyframes,
// otherwise a single constant - the same rule setDoubleParamValue uses).
static void setBoolParamValue(OfxParamSetHandle ps, const char *name, double time, bool v)
{
    OfxParamHandle h = nullptr;
    if (!ps || gParamHost->paramGetHandle(ps, name, &h, nullptr) != kOfxStatOK || !h)
        return;
    unsigned int nKeys = 0;
    gParamHost->paramGetNumKeys(h, &nKeys);
    if (nKeys > 0)
        gParamHost->paramSetValueAtTime(h, time, v ? 1 : 0);
    else
        gParamHost->paramSetValue(h, v ? 1 : 0);
}

// One small on-screen control button, in display (screen-trivial) space.
struct OverlayRect { double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0; };

// Learn the viewer viewport's bottom-left corner (canonical coords) from
// a pen event: canonical = origin + viewportPx * pixelScale. The corner
// in canonical coords depends on the current zoom, so the PixelScale at
// learning time is stored too - after a mouse-wheel zoom the learned
// corner is stale and overlayButtonRects falls back to the image corner
// until the next pen event at the new zoom recalibrates it.
static void cacheViewOrigin(OfxPropertySetHandle inArgs)
{
    double pen[2] = { 0.0, 0.0 }, ps[2] = { 1.0, 1.0 };
    int vp[2] = { 0, 0 };
    if (gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 0, &pen[0]) != kOfxStatOK ||
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 1, &pen[1]) != kOfxStatOK)
        return;
    if (gPropHost->propGetInt(inArgs, kOfxInteractPropPenViewportPosition, 0, &vp[0]) != kOfxStatOK ||
        gPropHost->propGetInt(inArgs, kOfxInteractPropPenViewportPosition, 1, &vp[1]) != kOfxStatOK)
        return;
    gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &ps[0]);
    gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &ps[1]);
    if (ps[0] <= 0.0 || ps[1] <= 0.0)
        return;
    gViewOriginX = pen[0] - vp[0] * ps[0];
    gViewOriginY = pen[1] - vp[1] * ps[1];
    gViewOriginPsX = ps[0];
    gViewOriginPsY = ps[1];
    gViewOriginValid = true;
}

// The control-box panel: a 3x2 grid of black buttons (like the AI
// Background Remover panel), anchored bottom-left of the viewer by
// default; Controller position can move it below/above the shape.
// Rows top-to-bottom: EDGE LOCK GUIDES / LABELS RESET CENTER.
// pts are DISPLAY-space points (only needed for shape-relative anchors).
static bool overlayButtonRects(const std::vector<OfxPointD> &dispPts, double psx, double psy,
                               OverlayRect out[6], OverlayRect *panelOut)
{
    if (dispPts.empty() || psx <= 0.0 || psy <= 0.0)
        return false;
    BBox b = bboxOf(dispPts);
    if (!b.valid)
        return false;
    const double S = std::max(50.0, std::min(200.0, gControllerSize)) / 100.0;
    const double bw = (gControllerLabels ? 92.0 : 34.0) * psx * S;
    const double bh = 30.0 * psy * S;
    const double gapX = 4.0 * psx * S, gapY = 4.0 * psy * S;
    const double padX = 6.0 * psx * S, padY = 6.0 * psy * S;
    const double panelW = 3.0 * bw + 2.0 * gapX + 2.0 * padX;
    const double panelH = 2.0 * bh + gapY + 2.0 * padY;
    const double marginX = 10.0 * psx, marginY = 10.0 * psy;

    double x = marginX, y = marginY;
    if (gControllerPos == 1) {          // below the shape (south), left-aligned
        x = b.x0;
        y = b.y0 - marginY - panelH;
    } else if (gControllerPos == 2) {   // above the shape (north), left-aligned
        x = b.x0;
        y = b.y1 + marginY;
    } else if (gViewOriginValid && gViewOriginPsX > 0.0 &&
               std::fabs(psx - gViewOriginPsX) / gViewOriginPsX < 0.02 &&
               std::fabs(psy - gViewOriginPsY) / gViewOriginPsY < 0.02) {
                                        // pinned to the viewer corner at this zoom
        x = gViewOriginX + marginX;
        y = gViewOriginY + marginY;
    } else {                            // fallback (start-up, or just after a
                                        // wheel zoom before the next click): the
                                        // image's bottom-left corner, panel mostly
                                        // outside to the left like the AI app panel
        x = 56.0 * psx * S - panelW;
        y = -2.0 * psy;
    }
    if (gControllerPos != 0) {          // shape-relative anchors clamp inside the frame
        if (gFrameExt[0] > 0.0) {
            double maxX = gFrameExt[0] - marginX - panelW;
            x = (maxX >= marginX) ? std::max(marginX, std::min(x, maxX)) : marginX;
        } else if (x < marginX) {
            x = marginX;
        }
        if (gFrameExt[1] > 0.0) {
            double maxY = gFrameExt[1] - marginY - panelH;
            y = (maxY >= marginY) ? std::max(marginY, std::min(y, maxY)) : marginY;
        } else if (y < marginY) {
            y = marginY;
        }
    }

    if (panelOut) {
        panelOut->x0 = x; panelOut->y0 = y;
        panelOut->x1 = x + panelW; panelOut->y1 = y + panelH;
    }
    for (int i = 0; i < 6; ++i) {
        int col = i % 3, row = i / 3;   // row 0 = top row (display Y is up)
        out[i].x0 = x + padX + col * (bw + gapX);
        out[i].x1 = out[i].x0 + bw;
        out[i].y1 = y + panelH - padY - row * (bh + gapY);
        out[i].y0 = out[i].y1 - bh;
    }
    return true;
}

// Fallback lettering for hosts whose Draw suite has no working drawText:
// a 3x5 pixel font drawn as tiny filled squares, only the letters the
// button names need (EDGE / LOCK / GUIDES). Colour is set by the caller.
static void drawTinyText(OfxDrawContextHandle ctx, const char *text, double cx, double cy, double px)
{
    static const int glyphs[][5] = {
        { 7, 4, 6, 4, 7 },   // E
        { 6, 5, 5, 5, 6 },   // D
        { 3, 4, 5, 5, 3 },   // G
        { 4, 4, 4, 4, 7 },   // L
        { 7, 5, 5, 5, 7 },   // O
        { 3, 4, 4, 4, 3 },   // C
        { 5, 6, 4, 6, 5 },   // K
        { 5, 5, 5, 5, 7 },   // U
        { 7, 2, 2, 2, 7 },   // I
        { 3, 4, 2, 1, 6 },   // S
        { 2, 5, 7, 5, 5 },   // A
        { 6, 5, 6, 5, 6 },   // B
        { 7, 4, 6, 4, 4 },   // F
        { 5, 7, 7, 5, 5 },   // N
        { 6, 5, 6, 5, 5 },   // R
        { 7, 2, 2, 2, 2 },   // T
    };
    static const char letters[] = "EDGLOCKUISABFNRT";
    int len = (int) std::strlen(text);
    if (len <= 0 || px <= 0.0)
        return;
    double total = (len * 4 - 1) * px;
    double x = cx - total * 0.5;
    double yTop = cy + 2.5 * px;   // display Y is up: row 0 is the top row
    for (int i = 0; i < len; ++i) {
        char ch = text[i];
        if (ch >= 'a' && ch <= 'z') ch = (char) (ch - 'a' + 'A');
        const int *g = nullptr;
        for (int k = 0; letters[k]; ++k)
            if (letters[k] == ch) { g = glyphs[k]; break; }
        if (g) {
            for (int row = 0; row < 5; ++row) {
                for (int col = 0; col < 3; ++col) {
                    if (!(g[row] & (4 >> col)))
                        continue;
                    OfxPointD cell[2] = { { x + i * 4.0 * px + col * px, yTop - (row + 1) * px },
                                          { x + i * 4.0 * px + (col + 1) * px, yTop - row * px } };
                    gDrawHost->draw(ctx, kOfxDrawPrimitiveRectangle, cell, 2);
                }
            }
        }
    }
}

// Draw the control box: black panel, gray borders, one button per action
// in a 3x2 grid (EDGE / LOCK / GUIDES / LABELS / RESET / CENTER), styled
// like the AI Background Remover panel. Toggle buttons show their state
// in the label (ON/OFF): ON = coloured text/border (pink, orange, cyan,
// green), OFF = light gray text on black. RESET/CENTER are momentary
// actions with white text.
static void drawOverlayButtons(OfxDrawContextHandle ctx, const OverlayRect r[6], const OverlayRect *panel)
{
    const bool on[6] = { gEdgeEditMode, gLockProp, gShowHandles, gControllerLabels, false, false };
    static const char *baseNames[6] = { "EDGE", "LOCK", "GUIDES", "LABELS", "RESET", "CENTER" };
    static const OfxRGBAColourF btnCol[6] = {
        { 0.95f, 0.30f, 0.65f, 1.0f },   // pink: edge
        { 1.00f, 0.55f, 0.05f, 1.0f },   // orange: lock
        { 0.00f, 0.80f, 0.95f, 1.0f },   // cyan: guides
        { 0.35f, 0.95f, 0.45f, 1.0f },   // green: labels
        { 0.92f, 0.92f, 0.94f, 1.0f },   // white: reset (action)
        { 0.92f, 0.92f, 0.94f, 1.0f },   // white: center (action)
    };
    const float op = (float) std::max(0.2, std::min(1.0, gControllerOpacity / 100.0));
    OfxRGBAColourF grayText = { 0.78f, 0.80f, 0.84f, 1.0f };
    OfxRGBAColourF grayEdge = { 0.55f, 0.57f, 0.62f, 1.0f };

    if (panel) {
        OfxRGBAColourF panelCol = { 0.04f, 0.04f, 0.05f, 0.92f * op };
        OfxPointD pc[2] = { { panel->x0, panel->y0 }, { panel->x1, panel->y1 } };
        gDrawHost->setColour(ctx, &panelCol);
        gDrawHost->draw(ctx, kOfxDrawPrimitiveRectangle, pc, 2);
        OfxPointD pb[4] = { { panel->x0, panel->y0 }, { panel->x1, panel->y0 },
                            { panel->x1, panel->y1 }, { panel->x0, panel->y1 } };
        gDrawHost->setColour(ctx, &grayEdge);
        gDrawHost->setLineWidth(ctx, 1.0f);
        gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, pb, 4);
    }

    for (int i = 0; i < 6; ++i) {
        OfxRGBAColourF bg = { 0.07f, 0.07f, 0.08f, 0.96f * op };
        OfxPointD corners[2] = { { r[i].x0, r[i].y0 }, { r[i].x1, r[i].y1 } };
        gDrawHost->setColour(ctx, &bg);
        gDrawHost->draw(ctx, kOfxDrawPrimitiveRectangle, corners, 2);

        OfxRGBAColourF edgeCol = (i < 4 && on[i]) ? btnCol[i] : grayEdge;
        edgeCol.a = op;
        OfxPointD border[4] = { { r[i].x0, r[i].y0 }, { r[i].x1, r[i].y0 },
                                { r[i].x1, r[i].y1 }, { r[i].x0, r[i].y1 } };
        gDrawHost->setColour(ctx, &edgeCol);
        gDrawHost->setLineWidth(ctx, 1.0f);
        gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, border, 4);

        double cy = (r[i].y0 + r[i].y1) * 0.5;
        double bh = r[i].y1 - r[i].y0;
        double cx = (r[i].x0 + r[i].x1) * 0.5;
        double iconCx = gControllerLabels ? r[i].x0 + bh * 0.62 : cx;
        OfxRGBAColourF ink = (i < 4) ? (on[i] ? btnCol[i] : grayText) : btnCol[i];
        ink.a = op;
        gDrawHost->setColour(ctx, &ink);
        gDrawHost->setLineWidth(ctx, 1.5f);
        if (i == 0) {                                   // diamond (edge)
            double hw = bh * 0.34, hh = bh * 0.32;
            OfxPointD d[4] = { { iconCx, cy - hh }, { iconCx + hw, cy }, { iconCx, cy + hh }, { iconCx - hw, cy } };
            gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, d, 4);
        } else if (i == 1) {                            // two overlapping squares (lock)
            double s2 = bh * 0.20, ox = bh * 0.20;
            for (int k = -1; k <= 1; k += 2) {
                double ccx = iconCx + k * ox;
                OfxPointD sq[4] = { { ccx - s2, cy - s2 }, { ccx + s2, cy - s2 },
                                    { ccx + s2, cy + s2 }, { ccx - s2, cy + s2 } };
                gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, sq, 4);
            }
        } else if (i == 2) {                            // eye (guides)
            double hw = bh * 0.38, hh = bh * 0.24;
            OfxPointD d[4] = { { iconCx - hw, cy }, { iconCx, cy - hh }, { iconCx + hw, cy }, { iconCx, cy + hh } };
            gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, d, 4);
            double s2 = bh * 0.08;
            OfxPointD dot[4] = { { iconCx - s2, cy - s2 }, { iconCx + s2, cy - s2 },
                                 { iconCx + s2, cy + s2 }, { iconCx - s2, cy + s2 } };
            gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, dot, 4);
        } else if (i == 3) {                            // "Aa"-ish tag (labels): small tag rect + dot
            double hw = bh * 0.34, hh = bh * 0.24;
            OfxPointD tag[4] = { { iconCx - hw, cy - hh }, { iconCx + hw, cy - hh },
                                 { iconCx + hw, cy + hh }, { iconCx - hw, cy + hh } };
            gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, tag, 4);
            OfxPointD ln[2] = { { iconCx - hw * 0.55, cy }, { iconCx + hw * 0.55, cy } };
            gDrawHost->draw(ctx, kOfxDrawPrimitiveLines, ln, 2);
        } else if (i == 4) {                            // circular arrow (reset)
            OfxPointD arc[8];
            for (int k = 0; k < 8; ++k) {
                double ang = (k / 8.0) * 3.14159265358979323846 * 1.5 + 0.4;
                arc[k].x = iconCx + bh * 0.30 * std::cos(ang);
                arc[k].y = cy + bh * 0.30 * std::sin(ang);
            }
            gDrawHost->draw(ctx, kOfxDrawPrimitiveLineStrip, arc, 8);
            OfxPointD tip = arc[7];
            OfxPointD ah[2] = { { tip.x - bh * 0.22, tip.y }, { tip.x + bh * 0.10, tip.y + bh * 0.10 } };
            gDrawHost->draw(ctx, kOfxDrawPrimitiveLines, ah, 2);
        } else {                                        // crosshair (center)
            double rr = bh * 0.28;
            OfxPointD circ[8];
            for (int k = 0; k < 8; ++k) {
                double ang = k * 3.14159265358979323846 / 4.0;
                circ[k].x = iconCx + rr * std::cos(ang);
                circ[k].y = cy + rr * std::sin(ang);
            }
            gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, circ, 8);
            OfxPointD cross[4] = { { iconCx - rr * 1.5, cy }, { iconCx + rr * 1.5, cy },
                                   { iconCx, cy - rr * 1.5 }, { iconCx, cy + rr * 1.5 } };
            gDrawHost->draw(ctx, kOfxDrawPrimitiveLines, cross, 4);
        }

        // Name (+ ON/OFF state for toggles), written next to the icon.
        if (gControllerLabels) {
            char label[24];
            if (i < 4)
                snprintf(label, sizeof(label), "%s %s", baseNames[i], on[i] ? "ON" : "OFF");
            else
                snprintf(label, sizeof(label), "%s", baseNames[i]);
            double textCx = (r[i].x0 + bh * 1.25 + r[i].x1) * 0.5;
            OfxPointD tp{ textCx, cy };
            gDrawHost->setColour(ctx, &ink);
            OfxStatus tst = kOfxStatFailed;
            if (gDrawHost->drawText)
                tst = gDrawHost->drawText(ctx, label, &tp,
                                          kOfxDrawTextAlignmentCenterH | kOfxDrawTextAlignmentCenterV);
            if (tst != kOfxStatOK)
                drawTinyText(ctx, label, textCx, cy, bh * 0.20);
        }
    }
}

// One control point: a small filled dot (white, cyan rim; orange while dragged).
static void drawPointMarker(OfxDrawContextHandle ctx, const OfxPointD &c, double rx, double ry, bool active)
{
    OfxPointD perim[8];
    for (int i = 0; i < 8; ++i) {
        double a = i * 3.14159265358979323846 / 4.0;
        perim[i].x = c.x + rx * std::cos(a);
        perim[i].y = c.y + ry * std::sin(a);
    }
    OfxRGBAColourF fill  = { 1.0f, 1.0f, 1.0f, 0.95f };
    OfxRGBAColourF fillA = { 1.0f, 0.62f, 0.0f, 1.0f };
    OfxRGBAColourF rim   = { 0.0f, 0.85f, 0.95f, 1.0f };
    OfxRGBAColourF rimA  = { 0.25f, 0.12f, 0.0f, 1.0f };
    gDrawHost->setColour(ctx, active ? &fillA : &fill);
    gDrawHost->draw(ctx, kOfxDrawPrimitivePolygon, perim, 8);
    gDrawHost->setColour(ctx, active ? &rimA : &rim);
    gDrawHost->setLineWidth(ctx, 1.5f);
    gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, perim, 8);
}

// Draw one small diamond handle (line loop), used for edge midpoints.
static void drawDiamondHandle(OfxDrawContextHandle ctx, const OfxPointD &c, double half)
{
    OfxPointD dm[4] = { { c.x, c.y - half }, { c.x + half, c.y },
                        { c.x, c.y + half }, { c.x - half, c.y } };
    gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, dm, 4);
}
static double gCornerR = 0.0;                             // global corner radius, canonical pixels
static double gCornerSmooth = 0.0;                        // corner smoothing, 0..1
static std::vector<double> gCornerMul;                    // per-corner radii (empty = use the global radius)
static TrackBlend gTrack;                                 // shape keyframes at the current time
static bool gTrackActive = false;                         // true = the shape is animated by shape keyframes (view only)

// Fake a filled polygon: horizontal lines between pairs of edge crossings.
static void drawScanlineFill(OfxDrawContextHandle ctx, const std::vector<OfxPointD> &poly, double step)
{
    if (poly.size() < 3 || step <= 0.0)
        return;

    double minY = poly[0].y, maxY = poly[0].y;
    for (const OfxPointD &p : poly) {
        minY = std::min(minY, p.y);
        maxY = std::max(maxY, p.y);
    }

    // Safety: never more than 3000 scanlines, whatever the zoom.
    if ((maxY - minY) / step > 3000.0)
        step = (maxY - minY) / 3000.0;

    std::vector<OfxPointD> segs;
    std::vector<double> xs;
    for (double y = minY + step * 0.5; y < maxY; y += step) {
        xs.clear();
        for (size_t i = 0; i < poly.size(); ++i) {
            const OfxPointD &a = poly[i];
            const OfxPointD &b = poly[(i + 1) % poly.size()];
            if ((a.y <= y && b.y > y) || (b.y <= y && a.y > y)) {
                double t = (y - a.y) / (b.y - a.y);
                xs.push_back(a.x + t * (b.x - a.x));
            }
        }
        std::sort(xs.begin(), xs.end());
        for (size_t k = 0; k + 1 < xs.size(); k += 2) {
            segs.push_back(OfxPointD{ xs[k], y });
            segs.push_back(OfxPointD{ xs[k + 1], y });
        }
    }
    if (!segs.empty())
        gDrawHost->draw(ctx, kOfxDrawPrimitiveLines, segs.data(), (int) segs.size());
}

// Refresh gPoints, gSlots and the transform values from this effect instance's parameters.
static bool loadPolygonParam(OfxPropertySetHandle inArgs)
{
    void *inst = nullptr;
    gPropHost->propGetPointer(inArgs, kOfxPropEffectInstance, 0, &inst);
    if (!inst)
        return false;

    OfxParamSetHandle paramSet = nullptr;
    gEffectHost->getParamSet((OfxImageEffectHandle) inst, &paramSet);

    ensureDefaultShape((OfxImageEffectHandle) inst, inArgs);   // a new effect starts as a Triangle

    double t = 0.0;
    gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &t);

    // Points always come from the slots, as fractions of the frame. No order = an empty shape.
    gPoints.clear();
    gSlots.clear();
    std::vector<OfxPointD> sp;
    if (readSlotPoints(paramSet, t, sp, &gSlots))
        gPoints = sp;
    gSlotMode = true;

    gScaleX = 1.0;
    gScaleY = 1.0;
    gRotCos = 1.0;
    gRotSin = 0.0;
    gCornerR = 0.0;

    double ext[2] = { 0.0, 0.0 };
    gFrameExt[0] = 0.0;
    gFrameExt[1] = 0.0;
    if (frameExtent((OfxImageEffectHandle) inst, t, ext)) {
        gFrameExt[0] = ext[0];
        gFrameExt[1] = ext[1];
        for (OfxPointD &p : gPoints) { p.x *= ext[0]; p.y *= ext[1]; }
    } else {
        gPoints.clear();
    }

    // Offsets: percent of the frame. Keep both the percent values (for
    // writing back during drags) and the canonical-pixel values.
    OfxParamHandle ox = nullptr, oy = nullptr;
    gOffXPct = 0.0;
    gOffYPct = 0.0;
    if (gParamHost->paramGetHandle(paramSet, "offsetX", &ox, nullptr) == kOfxStatOK && ox)
        gParamHost->paramGetValueAtTime(ox, t, &gOffXPct);
    if (gParamHost->paramGetHandle(paramSet, "offsetY", &oy, nullptr) == kOfxStatOK && oy)
        gParamHost->paramGetValueAtTime(oy, t, &gOffYPct);
    gOffX = gOffXPct * ext[0] / 100.0;
    gOffY = gOffYPct * ext[1] / 100.0;

    // Uniform Scale x the separate Width / Height sliders.
    OfxParamHandle scp = nullptr;
    double sv = 100.0;
    if (gParamHost->paramGetHandle(paramSet, "shapeScale", &scp, nullptr) == kOfxStatOK && scp)
        gParamHost->paramGetValueAtTime(scp, t, &sv);
    gWidthPct = 100.0;
    gHeightPct = 100.0;
    OfxParamHandle wh = nullptr;
    if (gParamHost->paramGetHandle(paramSet, "shapeWidth", &wh, nullptr) == kOfxStatOK && wh)
        gParamHost->paramGetValueAtTime(wh, t, &gWidthPct);
    OfxParamHandle hh = nullptr;
    if (gParamHost->paramGetHandle(paramSet, "shapeHeight", &hh, nullptr) == kOfxStatOK && hh)
        gParamHost->paramGetValueAtTime(hh, t, &gHeightPct);
    double suni = (sv > 0.0) ? sv / 100.0 : 1.0;
    gScaleX = suni * ((gWidthPct > 0.0) ? gWidthPct / 100.0 : 1.0);
    gScaleY = suni * ((gHeightPct > 0.0) ? gHeightPct / 100.0 : 1.0);

    OfxParamHandle rtp = nullptr;
    double rdeg = 0.0;
    if (gParamHost->paramGetHandle(paramSet, "shapeRotation", &rtp, nullptr) == kOfxStatOK && rtp)
        gParamHost->paramGetValueAtTime(rtp, t, &rdeg);
    double rrad = rdeg * 3.14159265358979323846 / 180.0;
    gRotDeg = rdeg;
    gRotCos = std::cos(rrad);
    gRotSin = std::sin(rrad);
    gCenX = ext[0] * 0.5;
    gCenY = ext[1] * 0.5;

    // Corner radius (percent of frame height) at this time, in canonical pixels.
    OfxParamHandle crp = nullptr;
    double crv = 0.0;
    if (gParamHost->paramGetHandle(paramSet, "cornerRadius", &crp, nullptr) == kOfxStatOK && crp)
        gParamHost->paramGetValueAtTime(crp, t, &crv);
    gCornerR = (crv > 0.0) ? crv * ext[1] / 100.0 : 0.0;

    OfxParamHandle smp = nullptr;
    double smv = 0.0;
    if (gParamHost->paramGetHandle(paramSet, "cornerSmoothing", &smp, nullptr) == kOfxStatOK && smp)
        gParamHost->paramGetValueAtTime(smp, t, &smv);
    gCornerSmooth = std::max(0.0, std::min(1.0, smv / 100.0));

    // Overlay toggles: Edge edit mode checkbox, viewer guides, aspect lock.
    gEdgeEditMode = false;
    {
        OfxParamHandle em = nullptr;
        int emv = 0;
        if (gParamHost->paramGetHandle(paramSet, "edgeEditMode", &em, nullptr) == kOfxStatOK && em)
            gParamHost->paramGetValueAtTime(em, t, &emv);
        gEdgeEditMode = (emv != 0);
    }
    gShowHandles = true;
    {
        OfxParamHandle sh = nullptr;
        int shv = 1;
        if (gParamHost->paramGetHandle(paramSet, "showHandles", &sh, nullptr) == kOfxStatOK && sh)
            gParamHost->paramGetValueAtTime(sh, t, &shv);
        gShowHandles = (shv != 0);
    }
    gLockProp = false;
    {
        OfxParamHandle lp = nullptr;
        int lpv = 0;
        if (gParamHost->paramGetHandle(paramSet, "lockProportions", &lp, nullptr) == kOfxStatOK && lp)
            gParamHost->paramGetValueAtTime(lp, t, &lpv);
        gLockProp = (lpv != 0);
    }
    // Button-bar adjustments (Viewer controls group in the Inspector).
    gControllerLabels = true;
    {
        OfxParamHandle cl = nullptr;
        int clv = 1;
        if (gParamHost->paramGetHandle(paramSet, "controllerLabels", &cl, nullptr) == kOfxStatOK && cl)
            gParamHost->paramGetValueAtTime(cl, t, &clv);
        gControllerLabels = (clv != 0);
    }
    gControllerSize = 100.0;
    {
        OfxParamHandle cs = nullptr;
        if (gParamHost->paramGetHandle(paramSet, "controllerSize", &cs, nullptr) == kOfxStatOK && cs)
            gParamHost->paramGetValueAtTime(cs, t, &gControllerSize);
        gControllerSize = std::max(50.0, std::min(200.0, gControllerSize));
    }
    gControllerPos = 0;
    {
        OfxParamHandle cp = nullptr;
        if (gParamHost->paramGetHandle(paramSet, "controllerPos", &cp, nullptr) == kOfxStatOK && cp)
            gParamHost->paramGetValueAtTime(cp, t, &gControllerPos);
        gControllerPos = std::max(0, std::min(2, gControllerPos));
    }
    gControllerOpacity = 90.0;
    {
        OfxParamHandle co = nullptr;
        if (gParamHost->paramGetHandle(paramSet, "controllerOpacity", &co, nullptr) == kOfxStatOK && co)
            gParamHost->paramGetValueAtTime(co, t, &gControllerOpacity);
        gControllerOpacity = std::max(20.0, std::min(100.0, gControllerOpacity));
    }

    syncShapeTrack(paramSet);   // keep the text copy of the Shape dropdown's keyframes up to date
    gTrackActive = trackBlend(paramSet, t, ext[0], ext[1], gTrack);
    syncVisibility(paramSet, inst, gSlots);
    readCornerMultipliers(paramSet, t, gSlots, gCornerMul);
    for (double &m : gCornerMul)
        m *= ext[1] / 100.0;   // percent of frame height -> canvas units: each value is that corner's own radius
    return true;
}

// V2 overlay entry point: draws with the host's DrawSuite instead of OpenGL.
OfxStatus overlayMainV2(const char *action, const void * /*handle*/,
                        OfxPropertySetHandle inArgs, OfxPropertySetHandle /*outArgs*/)
{
    if (strcmp(action, kOfxActionCreateInstance) == 0 ||
        strcmp(action, kOfxActionDestroyInstance) == 0) {
        char actionLine[256];
        snprintf(actionLine, sizeof(actionLine), "overlayV2: %s", action);
        logLine(actionLine);
    }

    if (strcmp(action, kOfxActionDescribe) == 0)        return kOfxStatOK;
    if (strcmp(action, kOfxActionCreateInstance) == 0)  return kOfxStatOK;
    if (strcmp(action, kOfxActionDestroyInstance) == 0) return kOfxStatOK;

    // Every action below reads parameters through the suites.
    if (!gPropHost || !gEffectHost || !gParamHost)
        return kOfxStatReplyDefault;

    // ---------------------------------------------------------------- Draw
    if (strcmp(action, kOfxInteractActionDraw) == 0 && gDrawHost) {
        // The draw context is passed to us as a property of the Draw action.
        void *ctxPtr = nullptr;
        gPropHost->propGetPointer(inArgs, kOfxInteractPropDrawContext, 0, &ctxPtr);
        OfxDrawContextHandle ctx = (OfxDrawContextHandle) ctxPtr;

        static bool drawNoInst = false;
        if (!loadPolygonParam(inArgs) && !drawNoInst) {
            logLine("draw: no effect instance in inArgs");
            drawNoInst = true;
        }

        // Shape keyframes in use: show the animated outline only. Picking Custom in the Shape dropdown
        // gives you the points back to edit.
        if (gTrackActive) {
            auto xf = [](std::vector<OfxPointD> &v) {
                for (OfxPointD &p : v) {
                    double dx = (p.x - gCenX) * gScaleX;
                    double dy = (p.y - gCenY) * gScaleY;
                    p.x = gCenX + dx * gRotCos - dy * gRotSin + gOffX;
                    p.y = gCenY + dx * gRotSin + dy * gRotCos + gOffY;
                }
            };
            std::vector<OfxPointD> ta = gTrack.a, tb = gTrack.b;
            xf(ta);
            xf(tb);
            std::vector<OfxPointD> mo;
            if (gTrack.hold) {
                std::vector<double> rr = gTrack.ra;   // Auto Key off: the shape of the current key, rounded
                mo = roundCornersSmooth(ta, 100.0, gCornerSmooth, &rr);
            } else {
                mo = morph::morphOutline(ta, gTrack.ra, tb, gTrack.rb, gTrack.t, false);
            }
            if (mo.size() >= 3) {
                double ps2[2] = { 1.0, 1.0 };
                gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &ps2[0]);
                gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &ps2[1]);
                OfxRGBAColourF cy = { 0.0f, 1.0f, 1.0f, 1.0f };
                OfxRGBAColourF fl = { 0.0f, 1.0f, 1.0f, 0.3f };
                gDrawHost->setColour(ctx, &fl);
                gDrawHost->setLineWidth(ctx, 2.0f);
                drawScanlineFill(ctx, mo, 2.0 * ps2[1]);
                gDrawHost->setColour(ctx, &cy);
                gDrawHost->setLineWidth(ctx, 3.0f);
                gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, mo.data(), (int) mo.size());
            }
            return kOfxStatOK;
        }

        // Draw the shape where the render puts it. The guard moves the points now and
        // moves them back automatically when Draw ends, at any return.
        struct ShiftGuard {
            std::vector<OfxPointD> saved;
            ShiftGuard() {
                saved = gPoints;
                for (OfxPointD &p : gPoints)
                    p = shapeToDisplay(p);
            }
            ~ShiftGuard() { gPoints = saved; }
        } shiftGuard;

        OfxRGBAColourF cyan = { 0.0f, 1.0f, 1.0f, 1.0f };

        double pscale[2] = { 1.0, 1.0 };
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &pscale[0]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &pscale[1]);

        if (gPoints.size() >= 3) {
            // The rounded polygon, the same shape the render uses. The crosses stay on the control points.
            std::vector<OfxPointD> shown = gCornerMul.empty() ? roundCornersSmooth(gPoints, gCornerR, gCornerSmooth)
                                                              : roundCornersSmooth(gPoints, 100.0, gCornerSmooth, &gCornerMul);   // base 100 = each value is the radius itself
            OfxRGBAColourF fill = { 0.0f, 1.0f, 1.0f, 0.16f };
            gDrawHost->setColour(ctx, &fill);
            gDrawHost->setLineWidth(ctx, 2.0f);
            drawScanlineFill(ctx, shown, 2.0 * pscale[1]);
            gDrawHost->setColour(ctx, &cyan);
            gDrawHost->setLineWidth(ctx, 2.0f);
            gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, shown.data(), (int) shown.size());
        } else if (gPoints.size() == 2) {
            gDrawHost->draw(ctx, kOfxDrawPrimitiveLineStrip, gPoints.data(), 2);
        }

        // Bounding-box controller: 8 square resize handles (corners + side
        // midpoints) on the shape bounds, dashed box, and a diamond handle
        // on each edge midpoint. Drawn in display space, so compute the
        // box from the shape-space points first (gPoints is currently in
        // display space inside the ShiftGuard).
        if (gPoints.size() >= 2 && gShowHandles) {
            BBox sb;                              // shape-space bounds (pre-transform)
            {
                std::vector<OfxPointD> shapePts = gPoints;
                for (OfxPointD &p : shapePts)
                    p = displayToShape(p);
                sb = bboxOf(shapePts);
            }
            if (sb.valid) {
                OfxPointD c[9] = {
                    { sb.x0, sb.y0 }, { (sb.x0 + sb.x1) * 0.5, sb.y0 }, { sb.x1, sb.y0 },
                    { sb.x1, (sb.y0 + sb.y1) * 0.5 }, { sb.x1, sb.y1 }, { (sb.x0 + sb.x1) * 0.5, sb.y1 },
                    { sb.x0, sb.y1 }, { sb.x0, (sb.y0 + sb.y1) * 0.5 }, { sb.x0, sb.y0 }
                };
                OfxPointD disp[9];
                for (int i = 0; i < 9; ++i)
                    disp[i] = shapeToDisplay(c[i]);

                // Solid light-gray box, like Resolve's own transform controller.
                {
                    OfxPointD bc[4] = { disp[0], disp[2], disp[4], disp[6] };
                    OfxRGBAColourF boxCol = { 0.85f, 0.87f, 0.90f, 0.95f };
                    gDrawHost->setColour(ctx, &boxCol);
                    gDrawHost->setLineWidth(ctx, 1.0f);
                    gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, bc, 4);
                }

                double half = 5.0 * pscale[0];    // ~10 screen px square handle
                OfxRGBAColourF hdFill = { 0.06f, 0.06f, 0.08f, 0.96f };
                OfxRGBAColourF hdEdge = { 0.92f, 0.92f, 0.94f, 1.0f };
                gDrawHost->setColour(ctx, &hdFill);
                gDrawHost->setLineWidth(ctx, 1.0f);
                for (int i = 0; i < 8; ++i)
                    drawSquareHandle(ctx, disp[i], half);
                gDrawHost->setColour(ctx, &hdEdge);
                gDrawHost->setLineWidth(ctx, 1.0f);
                for (int i = 0; i < 8; ++i)
                    drawSquareHandle(ctx, disp[i], half);

                // Center handle (drag = move) and rotation handle above the
                // top-middle, like Resolve's transform controller.
                {
                    OfxPointD centerDisp{ (disp[0].x + disp[4].x) * 0.5, (disp[0].y + disp[4].y) * 0.5 };
                    // center: black disc, light rim, white cross
                    {
                        OfxPointD perim[12];
                        double rx = 7.0 * pscale[0], ry = 7.0 * pscale[1];
                        for (int k = 0; k < 12; ++k) {
                            double ang = k * 3.14159265358979323846 / 6.0;
                            perim[k].x = centerDisp.x + rx * std::cos(ang);
                            perim[k].y = centerDisp.y + ry * std::sin(ang);
                        }
                        gDrawHost->setColour(ctx, &hdFill);
                        gDrawHost->draw(ctx, kOfxDrawPrimitivePolygon, perim, 12);
                        gDrawHost->setColour(ctx, &hdEdge);
                        gDrawHost->setLineWidth(ctx, 1.0f);
                        gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, perim, 12);
                        OfxPointD cross[4] = {
                            { centerDisp.x - 4.5 * pscale[0], centerDisp.y }, { centerDisp.x + 4.5 * pscale[0], centerDisp.y },
                            { centerDisp.x, centerDisp.y - 4.5 * pscale[1] }, { centerDisp.x, centerDisp.y + 4.5 * pscale[1] }
                        };
                        gDrawHost->draw(ctx, kOfxDrawPrimitiveLines, cross, 4);
                    }
                    // rotation: stem + black disc with light rim and centre dot
                    {
                        double avgPs = (pscale[0] + pscale[1]) * 0.5;
                        OfxPointD rot = rotationHandleDisplay(centerDisp, disp[1], avgPs);
                        OfxPointD stem[2] = { disp[1], rot };
                        OfxRGBAColourF stemCol = { 0.85f, 0.87f, 0.90f, 0.95f };
                        gDrawHost->setColour(ctx, &stemCol);
                        gDrawHost->setLineWidth(ctx, 1.0f);
                        gDrawHost->draw(ctx, kOfxDrawPrimitiveLines, stem, 2);
                        OfxPointD perim[12];
                        double rx = 8.0 * pscale[0], ry = 8.0 * pscale[1];
                        for (int k = 0; k < 12; ++k) {
                            double ang = k * 3.14159265358979323846 / 6.0;
                            perim[k].x = rot.x + rx * std::cos(ang);
                            perim[k].y = rot.y + ry * std::sin(ang);
                        }
                        gDrawHost->setColour(ctx, &hdFill);
                        gDrawHost->draw(ctx, kOfxDrawPrimitivePolygon, perim, 12);
                        gDrawHost->setColour(ctx, &hdEdge);
                        gDrawHost->setLineWidth(ctx, 1.0f);
                        gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, perim, 12);
                        OfxPointD dot[8];
                        double drx = 2.5 * pscale[0], dry = 2.5 * pscale[1];
                        for (int k = 0; k < 8; ++k) {
                            double ang = k * 3.14159265358979323846 / 4.0;
                            dot[k].x = rot.x + drx * std::cos(ang);
                            dot[k].y = rot.y + dry * std::sin(ang);
                        }
                        gDrawHost->draw(ctx, kOfxDrawPrimitivePolygon, dot, 8);
                    }
                }

                // Diamonds on edge midpoints: only shown while edge editing is
                // actually available (Edge edit mode on, or Ctrl held), so the
                // normal view stays clean.
                if (gPoints.size() >= 3 && (gEdgeEditMode || ctrlHeld())) {
                    gDrawHost->setColour(ctx, &hdFill);
                    gDrawHost->setLineWidth(ctx, 1.0f);
                    const size_t nn = gPoints.size();
                    for (size_t i = 0; i < nn; ++i) {
                        OfxPointD mid{ (gPoints[i].x + gPoints[(i + 1) % nn].x) * 0.5,
                                       (gPoints[i].y + gPoints[(i + 1) % nn].y) * 0.5 };
                        drawDiamondHandle(ctx, mid, half);
                    }
                }
            }
        }

        // Small dot on every control point (the dragged one turns orange).
        for (size_t i = 0; i < gPoints.size(); ++i)
            drawPointMarker(ctx, gPoints[i], 5.0 * pscale[0], 5.0 * pscale[1],
                            gDragIndex == (int) i);

        // Colourful on-screen control panel (bottom-left of the viewer by
        // default; Inspector > Viewer controls moves/scales it). Always
        // visible, even with the guides off, so they can be turned back on.
        {
            OverlayRect rects[6], panel;
            if (overlayButtonRects(gPoints, pscale[0], pscale[1], rects, &panel))
                drawOverlayButtons(ctx, rects, &panel);
        }

        return kOfxStatOK;
    }

    // ------------------------------------------------------------- PenDown
    if (strcmp(action, kOfxInteractActionPenDown) == 0) {
        cacheViewOrigin(inArgs);
        loadPolygonParam(inArgs);

        double penArr[2] = { 0.0, 0.0 };
        double scale[2] = { 1.0, 1.0 };
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 0, &penArr[0]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 1, &penArr[1]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &scale[0]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &scale[1]);
        OfxPointD rawPen{ penArr[0], penArr[1] };
        OfxPointD pen = displayToShape(rawPen);   // shape space

        gDragIndex = -1;
        endDrag();
        if (gTrackActive) {          // shape keyframes: the outline is view only
            return kOfxStatOK;
        }
        if (gPoints.empty()) {
            if (gSlotMode) {
                // Empty shape: a click seeds a tiny triangle (same as always) and starts dragging
                // its first point. (Only when the order is simply empty; points exist but order
                // empty handled by ensureDefaultShape in loadPolygonParam.)
            }
            return kOfxStatOK;
        }

        // ---- 0) On-screen control box ------------------------------------
        // EDGE / LOCK / GUIDES / LABELS toggle their Inspector parameters;
        // RESET zeroes scale/width/height/rotation/offset, CENTER zeroes
        // the offsets. Clicking starts no drag.
        {
            std::vector<OfxPointD> dispPts = gPoints;
            for (OfxPointD &p : dispPts)
                p = shapeToDisplay(p);
            OverlayRect rects[6], panel;
            if (overlayButtonRects(dispPts, scale[0], scale[1], rects, &panel)) {
                for (int i = 0; i < 6; ++i) {
                    if (rawPen.x >= rects[i].x0 && rawPen.x <= rects[i].x1 &&
                        rawPen.y >= rects[i].y0 && rawPen.y <= rects[i].y1) {
                        void *binst = nullptr;
                        gPropHost->propGetPointer(inArgs, kOfxPropEffectInstance, 0, &binst);
                        if (binst) {
                            OfxParamSetHandle bps = nullptr;
                            gEffectHost->getParamSet((OfxImageEffectHandle) binst, &bps);
                            double bt = 0.0;
                            gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &bt);
                            gParamHost->paramEditBegin(bps, "Viewer button");
                            if (i < 4) {
                                const char *names[4] = { "edgeEditMode", "lockProportions",
                                                         "showHandles", "controllerLabels" };
                                bool cur[4] = { gEdgeEditMode, gLockProp, gShowHandles, gControllerLabels };
                                setBoolParamValue(bps, names[i], bt, !cur[i]);
                            } else if (i == 4) {   // RESET: transforms back to defaults
                                setDoubleParamValue(bps, "shapeScale", bt, 100.0);
                                setDoubleParamValue(bps, "shapeWidth", bt, 100.0);
                                setDoubleParamValue(bps, "shapeHeight", bt, 100.0);
                                setDoubleParamValue(bps, "shapeRotation", bt, 0.0);
                                setDoubleParamValue(bps, "offsetX", bt, 0.0);
                                setDoubleParamValue(bps, "offsetY", bt, 0.0);
                            } else {               // CENTER: offsets to zero
                                setDoubleParamValue(bps, "offsetX", bt, 0.0);
                                setDoubleParamValue(bps, "offsetY", bt, 0.0);
                            }
                            gParamHost->paramEditEnd(bps);
                            logLine(i == 0 ? "viewer button: edge mode toggled"
                                   : i == 1 ? "viewer button: lock proportions toggled"
                                   : i == 2 ? "viewer button: guides toggled"
                                   : i == 3 ? "viewer button: labels toggled"
                                   : i == 4 ? "viewer button: transform reset"
                                            : "viewer button: shape centred");
                        }
                        return kOfxStatOK;
                    }
                }
            }
        }

        // Alt held: delete the grabbed point by removing its slot from order. Never add one.
        // (Windows-only check kept from the original code; extended to Ctrl below.)
        {
            bool altHeld = keyHeldWin(VK_MENU);
            if (altHeld && gSlotMode) {
                double radius = 12.0 * scale[0] / std::max(std::fabs(gScaleX), 1e-9);
                int hit = -1;
                for (size_t i = 0; i < gPoints.size(); ++i) {
                    double dx = gPoints[i].x - pen.x;
                    double dy = gPoints[i].y - pen.y;
                    if (dx * dx + dy * dy <= radius * radius) { hit = (int) i; break; }
                }
                if (hit >= 0 && hit < (int) gSlots.size()) {
                    std::vector<int> rest = gSlots;
                    rest.erase(rest.begin() + hit);
                    std::string restOrd;
                    for (size_t i = 0; i < rest.size(); ++i) {
                        if (i) restOrd += ",";
                        restOrd += std::to_string(rest[i]);
                    }
                    void *dinst = nullptr;
                    gPropHost->propGetPointer(inArgs, kOfxPropEffectInstance, 0, &dinst);
                    if (dinst)
                        writeOrderOnly((OfxImageEffectHandle) dinst, restOrd.c_str());
                    char dl[64];
                    snprintf(dl, sizeof(dl), "slot point deleted: %d left", (int) rest.size());
                    logLine(dl);
                }
                return kOfxStatOK;
            }
        }

        if (!gSlotMode)
            return kOfxStatOK;

        // ---- 1) Control points: grab to drag one point -------------------
        {
            double rX = 12.0 * scale[0] / std::max(std::fabs(gScaleX), 1e-9);
            double rY = 12.0 * scale[1] / std::max(std::fabs(gScaleY), 1e-9);
            for (size_t i = 0; i < gPoints.size(); ++i) {
                double dx = std::fabs(gPoints[i].x - pen.x) / std::max(rX, 1e-9);
                double dy = std::fabs(gPoints[i].y - pen.y) / std::max(rY, 1e-9);
                if (dx * dx + dy * dy <= 1.0) {
                    gDragIndex = (int) i;
                    return kOfxStatOK;   // a click on a point only grabs it
                }
            }
        }

        BBox bb = bboxOf(gPoints);
        const bool ctrl = ctrlHeld();
        const bool edgeMode = gEdgeEditMode || ctrl;

        // ---- 1b) Rotation handle (above the box, transform-controller style)
        if (gShowHandles && bb.valid && gPoints.size() >= 2) {
            OfxPointD centerDisp = shapeToDisplay(OfxPointD{ (bb.x0 + bb.x1) * 0.5, (bb.y0 + bb.y1) * 0.5 });
            OfxPointD topMidDisp = shapeToDisplay(OfxPointD{ (bb.x0 + bb.x1) * 0.5, bb.y0 });
            double avgPs = (scale[0] + scale[1]) * 0.5;
            OfxPointD rot = rotationHandleDisplay(centerDisp, topMidDisp, avgPs);
            double rdx = rawPen.x - rot.x, rdy = rawPen.y - rot.y;
            double rrad2 = 12.0 * avgPs;
            if (rdx * rdx + rdy * rdy <= rrad2 * rrad2) {
                beginDrag(DM_Rotate, pen, rawPen);
                gDragRotDeg0 = gRotDeg;
                gDragCenterDisp = shapeToDisplay(OfxPointD{ gCenX, gCenY });
                return kOfxStatOK;
            }
        }

        // ---- 2) Bounding-box resize handles ------------------------------
        if (bb.valid && gPoints.size() >= 2 && gShowHandles) {
            OfxPointD handles[8] = {
                { bb.x0, bb.y0 }, { (bb.x0 + bb.x1) * 0.5, bb.y0 }, { bb.x1, bb.y0 },
                { bb.x1, (bb.y0 + bb.y1) * 0.5 }, { bb.x1, bb.y1 }, { (bb.x0 + bb.x1) * 0.5, bb.y1 },
                { bb.x0, bb.y1 }, { bb.x0, (bb.y0 + bb.y1) * 0.5 }
            };
            const double hRadX = 10.0 * scale[0] / std::max(std::fabs(gScaleX), 1e-9);
            const double hRayY = 10.0 * scale[1] / std::max(std::fabs(gScaleY), 1e-9);
            for (int i = 0; i < 8; ++i) {
                double dx = std::fabs(handles[i].x - pen.x) / std::max(hRadX, 1e-9);
                double dy = std::fabs(handles[i].y - pen.y) / std::max(hRayY, 1e-9);
                if (dx * dx + dy * dy <= 1.0) {
                    beginDrag(DM_Resize, pen, rawPen);
                    gDragHandlePt = handles[i];
                    // Opposite corner (or opposite edge midpoint for side handles).
                    static const int oppIdx[8] = { 4, 5, 6, 7, 0, 1, 2, 3 };
                    gDragOppPt = handles[oppIdx[i]];
                    gDragMoveX = (i != 1 && i != 5);   // top/bottom-middle: width is fixed
                    gDragMoveY = (i != 3 && i != 7);   // left/right-middle: height is fixed
                    if (i == 1 || i == 5) { gDragOppPt.x = gDragHandlePt.x; }
                    if (i == 3 || i == 7) { gDragOppPt.y = gDragHandlePt.y; }
                    return kOfxStatOK;
                }
            }
        }

        // ---- 3) Edge move (diamond midpoint or anywhere near an edge) ----
        if (edgeMode && gPoints.size() >= 2) {
            double best = 1e300;
            int bestEdge = -1;
            const double radX = 12.0 * scale[0] / std::max(std::fabs(gScaleX), 1e-9);
            const double radY = 12.0 * scale[1] / std::max(std::fabs(gScaleY), 1e-9);
            const size_t n = gPoints.size();
            const size_t nEdges = (n >= 3) ? n : 1;
            for (size_t i = 0; i < nEdges; ++i) {
                OfxPointD a = gPoints[i];
                OfxPointD b = gPoints[(i + 1) % n];
                double d2 = distSqToSegment(pen, a, b);
                double tol = std::max(radX, radY);
                if (d2 <= tol * tol && d2 < best) { best = d2; bestEdge = (int) i; }
            }
            if (bestEdge >= 0) {
                beginDrag(DM_Edge, pen, rawPen);
                gDragEdge = bestEdge;
                return kOfxStatOK;
            }
        }

        // ---- 3b) Center handle: drag = move (transform-controller style) --
        if (gShowHandles && bb.valid && gPoints.size() >= 2) {
            OfxPointD centerDisp = shapeToDisplay(OfxPointD{ (bb.x0 + bb.x1) * 0.5, (bb.y0 + bb.y1) * 0.5 });
            double avgPs = (scale[0] + scale[1]) * 0.5;
            double cdx = rawPen.x - centerDisp.x, cdy = rawPen.y - centerDisp.y;
            double crad = 10.0 * avgPs;
            if (cdx * cdx + cdy * cdy <= crad * crad) {
                beginDrag(DM_Move, pen, rawPen);
                return kOfxStatOK;
            }
        }

        // ---- 4) Click inside the shape: move the whole shape -------------
        if (gPoints.size() >= 3 && insidePolygon(gPoints, pen.x, pen.y)) {
            beginDrag(DM_Move, pen, rawPen);
            return kOfxStatOK;
        }

        // ---- 5) Click on/near an edge (no edge mode): add a point there --
        if (gPoints.size() >= 2) {
            const double rad = 12.0 * std::max(scale[0], scale[1]) /
                               std::max(std::min(std::fabs(gScaleX), std::fabs(gScaleY)), 1e-9);
            double best = rad * rad;
            size_t insertAt = gPoints.size();
            bool foundEdge = false;
            const size_t n = gPoints.size();
            const size_t nEdges = (n >= 3) ? n : 1;
            for (size_t i = 0; i < nEdges; ++i) {
                double d2 = distSqToSegment(pen, gPoints[i], gPoints[(i + 1) % n]);
                if (d2 <= best) { best = d2; insertAt = i + 1; foundEdge = true; }
            }
            if (foundEdge) {
                // Add the new point on that edge and grab it so it can be pulled right away.
                bool used[kMaxPts] = {};
                for (int s : gSlots)
                    if (s >= 0 && s < kMaxPts) used[s] = true;
                int freeSlot = -1;
                for (int s = 0; s < kMaxPts; ++s)
                    if (!used[s]) { freeSlot = s; break; }
                if (freeSlot >= 0) {
                    std::vector<int> newSlots = gSlots;
                    newSlots.insert(newSlots.begin() + insertAt, freeSlot);
                    std::string ord;
                    for (size_t i = 0; i < newSlots.size(); ++i) {
                        if (i) ord += ",";
                        ord += std::to_string(newSlots[i]);
                    }
                    void *inst = nullptr;
                    gPropHost->propGetPointer(inArgs, kOfxPropEffectInstance, 0, &inst);
                    if (inst)
                        writeSlotPoint((OfxImageEffectHandle) inst, inArgs, freeSlot, pen, ord.c_str());
                    // Keep the local copies in sync: PenMotion drags by index into these.
                    gSlots = newSlots;
                    gPoints.insert(gPoints.begin() + insertAt, pen);
                    gDragIndex = (int) insertAt;   // grab the new point immediately
                    return kOfxStatOK;
                }
                logLine("add point: all slots used");
                return kOfxStatOK;
            }
        }

        // ---- 6) Click on empty space: add a point (original behaviour) ---
        {
            bool used[kMaxPts] = {};
            for (int s : gSlots)
                if (s >= 0 && s < kMaxPts) used[s] = true;
            int freeSlot = -1;
            for (int s = 0; s < kMaxPts; ++s)
                if (!used[s]) { freeSlot = s; break; }
            if (freeSlot < 0) {
                logLine("add point: all slots used");
                return kOfxStatOK;
            }
            std::vector<int> newSlots = gSlots;
            newSlots.push_back(freeSlot);
            std::string ord;
            for (size_t i = 0; i < newSlots.size(); ++i) {
                if (i) ord += ",";
                ord += std::to_string(newSlots[i]);
            }
            void *inst = nullptr;
            gPropHost->propGetPointer(inArgs, kOfxPropEffectInstance, 0, &inst);
            if (inst)
                writeSlotPoint((OfxImageEffectHandle) inst, inArgs, freeSlot, pen, ord.c_str());
            gSlots = newSlots;
            gPoints.push_back(pen);
            gDragIndex = (int) (newSlots.size() - 1);
            return kOfxStatOK;
        }
    }

    // ----------------------------------------------------------- PenMotion
    if (strcmp(action, kOfxInteractActionPenMotion) == 0) {
        if (gDragMode == DM_None && gDragIndex < 0)
            return kOfxStatReplyDefault;

        double penArr[2] = { 0.0, 0.0 };
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 0, &penArr[0]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 1, &penArr[1]);
        OfxPointD rawPen{ penArr[0], penArr[1] };

        void *inst = nullptr;
        gPropHost->propGetPointer(inArgs, kOfxPropEffectInstance, 0, &inst);
        if (!inst)
            return kOfxStatReplyDefault;
        OfxParamSetHandle paramSet = nullptr;
        gEffectHost->getParamSet((OfxImageEffectHandle) inst, &paramSet);
        if (!paramSet)
            return kOfxStatReplyDefault;
        double t = 0.0;
        gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &t);

        if (gDragMode == DM_Point || (gDragMode == DM_None && gDragIndex >= 0)) {
            // Dragging one control point (the original behaviour).
            if (gDragIndex < 0 || gDragIndex >= (int) gPoints.size() || gDragIndex >= (int) gSlots.size())
                return kOfxStatReplyDefault;
            OfxPointD pen = displayToShape(rawPen);
            gPoints[gDragIndex] = pen;
            writeSlotPoint((OfxImageEffectHandle) inst, inArgs, gSlots[gDragIndex], pen);
            return kOfxStatOK;
        }

        if (gDragMode == DM_Edge) {
            const size_t n = gDragStartPoints.size();
            if (n < 2 || gDragEdge < 0 || gDragEdge >= (int) n)
                return kOfxStatReplyDefault;
            OfxPointD pen = displayToShapeScaled(rawPen, gDragScaleX0, gDragScaleY0);
            OfxPointD a0 = gDragStartPoints[gDragEdge];
            OfxPointD b0 = gDragStartPoints[(gDragEdge + 1) % n];
            double ex = b0.x - a0.x, ey = b0.y - a0.y;
            double len = std::sqrt(ex * ex + ey * ey);
            if (len <= 1e-12)
                return kOfxStatReplyDefault;
            double nx = -ey / len, ny = ex / len;          // unit normal
            double d = (pen.x - gDragStartShape.x) * nx + (pen.y - gDragStartShape.y) * ny;
            OfxPointD pa{ a0.x + nx * d, a0.y + ny * d };
            OfxPointD pb{ b0.x + nx * d, b0.y + ny * d };
            gParamHost->paramEditBegin(paramSet, "Move edge");
            writePointRaw(paramSet, t, gSlots[gDragEdge], pa);
            writePointRaw(paramSet, t, gSlots[(gDragEdge + 1) % n], pb);
            setShapeKindCustom(paramSet);
            gParamHost->paramEditEnd(paramSet);
            return kOfxStatOK;
        }

        if (gDragMode == DM_Move) {
            if (gFrameExt[0] <= 0.0 || gFrameExt[1] <= 0.0)
                return kOfxStatReplyDefault;
            double dxPct = ((rawPen.x - gDragStartRaw.x) / gFrameExt[0]) * 100.0;
            double dyPct = ((rawPen.y - gDragStartRaw.y) / gFrameExt[1]) * 100.0;
            if (shiftHeld()) {   // Shift: lock to the dominant axis
                if (std::fabs(dxPct) >= std::fabs(dyPct)) dyPct = 0.0; else dxPct = 0.0;
            }
            gParamHost->paramEditBegin(paramSet, "Move shape");
            setDoubleParamValue(paramSet, "offsetX", t, gDragOffXPct0 + dxPct);
            setDoubleParamValue(paramSet, "offsetY", t, gDragOffYPct0 + dyPct);
            gParamHost->paramEditEnd(paramSet);
            return kOfxStatOK;
        }

        if (gDragMode == DM_Rotate) {
            double v0x = gDragStartRaw.x - gDragCenterDisp.x;
            double v0y = gDragStartRaw.y - gDragCenterDisp.y;
            double v1x = rawPen.x - gDragCenterDisp.x;
            double v1y = rawPen.y - gDragCenterDisp.y;
            if ((v0x * v0x + v0y * v0y) <= 1e-12 || (v1x * v1x + v1y * v1y) <= 1e-12)
                return kOfxStatReplyDefault;
            double a0 = std::atan2(v0y, v0x);
            double a1 = std::atan2(v1y, v1x);
            double diff = std::atan2(std::sin(a1 - a0), std::cos(a1 - a0));   // wrapped to [-pi, pi]
            double ddeg = diff * 180.0 / 3.14159265358979323846;
            double newRot = std::max(-3600.0, std::min(3600.0, gDragRotDeg0 + ddeg));
            gParamHost->paramEditBegin(paramSet, "Rotate shape");
            setDoubleParamValue(paramSet, "shapeRotation", t, newRot);
            gParamHost->paramEditEnd(paramSet);
            return kOfxStatOK;
        }

        if (gDragMode == DM_Resize) {
            const size_t n = gDragStartPoints.size();
            if (n < 2)
                return kOfxStatReplyDefault;
            OfxPointD pen = displayToShapeScaled(rawPen, gDragScaleX0, gDragScaleY0);
            BBox bb0 = bboxOf(gDragStartPoints);
            if (!bb0.valid || bb0.x1 - bb0.x0 <= 1e-9 || bb0.y1 - bb0.y0 <= 1e-9)
                return kOfxStatReplyDefault;

            double fx = 1.0, fy = 1.0;
            const double o0 = gDragOppPt.x, h0 = gDragHandlePt.x;
            const double o0y = gDragOppPt.y, h0y = gDragHandlePt.y;
            if (gDragMoveX && std::fabs(h0 - o0) > 1e-9) {
                double nh = pen.x;
                fx = (nh - o0) / (h0 - o0);
                if (fx < 0.02) fx = 0.02;
            }
            const bool isCorner = gDragMoveX && gDragMoveY;
            if (gDragMoveY && std::fabs(h0y - o0y) > 1e-9) {
                double nh = pen.y;
                fy = (nh - o0y) / (h0y - o0y);
                if (fy < 0.02) fy = 0.02;
            }
            if (isCorner && (shiftHeld() || ctrlHeld() || gLockProp)) {
                double f = std::fabs(fx) >= std::fabs(fy) ? fx : fy;
                fx = fy = f;
            }

            // Points: scale about the fixed opposite handle, in shape space.
            std::vector<OfxPointD> newPts = gDragStartPoints;
            for (OfxPointD &p : newPts) {
                if (gDragMoveX) p.x = gDragOppPt.x + (p.x - gDragOppPt.x) * fx;
                if (gDragMoveY) p.y = gDragOppPt.y + (p.y - gDragOppPt.y) * fy;
            }

            // Two ways to carry the resize:
            //  - Width/Height at 100 (the usual case): scale the points about
            //    the fixed opposite handle. Exact in shape space, works at any
            //    rotation, and the sliders keep reading 100.
            //  - Width/Height moved: scale the sliders instead. The points stay
            //    put and Render's transform (uniform about the frame center)
            //    does the work; the opposite-handle anchor then does not hold
            //    exactly, but the size still follows the drag.
            const bool slidersAt100 =
                std::fabs(gDragWidthPct0 - 100.0) < 1e-9 && std::fabs(gDragHeightPct0 - 100.0) < 1e-9;

            gParamHost->paramEditBegin(paramSet, "Resize shape");
            if (slidersAt100) {
                for (size_t i = 0; i < n && i < gSlots.size(); ++i)
                    writePointRaw(paramSet, t, gSlots[i], newPts[i]);
                setShapeKindCustom(paramSet);
            } else {
                // Sliders carry the resize (points untouched, geometry scales
                // uniformly about the frame center exactly as Render does).
                double newW = gDragWidthPct0, newH = gDragHeightPct0;
                if (gDragMoveX) newW = std::max(1.0, std::min(1000.0, gDragWidthPct0 * fx));
                if (gDragMoveY) newH = std::max(1.0, std::min(1000.0, gDragHeightPct0 * fy));
                setDoubleParamValue(paramSet, "shapeWidth", t, newW);
                setDoubleParamValue(paramSet, "shapeHeight", t, newH);
            }
            gParamHost->paramEditEnd(paramSet);
            return kOfxStatOK;
        }

        return kOfxStatReplyDefault;
    }

    // --------------------------------------------------------------- PenUp
    if (strcmp(action, kOfxInteractActionPenUp) == 0 && (gDragMode != DM_None || gDragIndex >= 0)) {
        endDrag();
        return kOfxStatOK;
    }
    return kOfxStatReplyDefault;
}
