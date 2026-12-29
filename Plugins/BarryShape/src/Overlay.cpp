// Overlay.cpp
// ---------------------------------------------------------------------------
// LAYER 3 of the UI structure: VIEWPORT - drawing + pointer input only.
// This file draws the shape, handles and on-screen controller, and turns
// drags into parameter writes - exclusively through Layer 2 (ParamValues,
// bound at the action's time). It defines no parameters (Layer 1:
// ParamDefs) and does no render work (Render.cpp); Plugin.cpp wires the
// overlay actions to this file.
// ---------------------------------------------------------------------------
// Only the keyboard-modifier checks (Alt-delete, Ctrl edge drag, Shift locks) are Windows-specific; the rest
// is plain OFX, so the plugin also builds on Linux/macOS hosts.
#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#endif
#include "Overlay.h"
#include "ParamDefs.h"
#include "ParamValues.h"
#include "ShapeData.h"
#include "Inspector.h"
#include "Geometry.h"
#include "OverlayMath.h"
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
#include <map>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Overlay state is kept per effect instance. OFX calls are synchronous, so the
// existing drawing/drag helpers can keep using the short names below: the
// guard at overlayMainV2 copies the current instance's state into gState and
// writes it back on every return. No geometry or drag state is shared between
// two Resolve nodes.
// ---------------------------------------------------------------------------
enum DragMode { DM_None, DM_Point, DM_Edge, DM_Move, DM_Resize, DM_Rotate };

struct OverlayState {
    int  gDragIndex = -1;                  // point being dragged, -1 = none
    std::vector<int> gSlots;               // gSlots[i] = slot number of gPoints[i]
    bool gSlotMode = false;
    std::vector<OfxPointD> gPoints;        // control points, canonical pixels (before transform)

    double gOffX = 0.0, gOffY = 0.0;                   // shape offset, canonical units
    double gOffXPct = 0.0, gOffYPct = 0.0;             // shape offset, Inspector percent values
    double gScaleX = 1.0, gScaleY = 1.0;               // Scale x Width / Scale x Height
    double gWidthPct = 100.0, gHeightPct = 100.0;      // Width / Height slider values (percent)
    double gCenX = 0.0, gCenY = 0.0;                   // frame center the transform scales around
    double gFrameExt[2] = { 0.0, 0.0 };                // frame size, canonical units (0 = unknown)
    double gRotCos = 1.0, gRotSin = 0.0;               // shape rotation
    double gRotDeg = 0.0;                              // shape rotation, degrees (for the rotate drag)
    bool   gResizeMode = true;                         // bounding-box resize/rotate handles
    bool   gCropMode = false;                          // independent edge dragging
    bool   gAddPointMode = false;                      // point editing is opt-in; transform is the default
    bool   gEdgeEditMode = false;                      // old saved Edge edit checkbox
    bool   gShowHandles = true;                        // bounding-box guides in the viewer
    bool   gLockProp = false;                          // corner drags keep proportions
    bool   gControllerLabels = true;                   // names written on the viewer buttons
    double gControllerSize = 100.0;                    // button bar size, percent
    int    gControllerPos = 0;                         // 0 bottom-left, 1 below shape, 2 above shape
    double gControllerOpacity = 90.0;                  // button bar opacity, percent
    double gBtnUnitX = 1.0, gBtnUnitY = 1.0;           // canonical units per toolbar pixel
    bool   gViewOriginValid = false;                   // viewer corner learned at current zoom?
    double gViewOriginX = 0.0, gViewOriginY = 0.0;     // canonical coords of the viewer viewport's (0,0)
    double gViewOriginPsX = 0.0, gViewOriginPsY = 0.0; // PixelScale when it was learned
    double gViewAnchorX = 0.0, gViewAnchorY = 0.0;     // pen's canonical point then

    // What a drag grabbed (set on PenDown, used on PenMotion until PenUp).
    DragMode gDragMode = DM_None;
    int    gDragEdge = -1;                              // segment index for DM_Edge
    OfxPointD gDragStartShape = { 0.0, 0.0 };           // PenDown position, shape space
    OfxPointD gDragStartRaw = { 0.0, 0.0 };             // PenDown position, display space
    std::vector<OfxPointD> gDragStartPoints;            // all points at PenDown, shape space
    double gDragOffXPct0 = 0.0, gDragOffYPct0 = 0.0;    // offset params at PenDown
    double gDragWidthPct0 = 100.0, gDragHeightPct0 = 100.0;
    double gDragScaleX0 = 1.0, gDragScaleY0 = 1.0;      // total x/y scale at PenDown
    double gDragOffX0 = 0.0, gDragOffY0 = 0.0;          // canonical offset at PenDown
    double gDragRotCos0 = 1.0, gDragRotSin0 = 0.0;      // rotation at PenDown
    double gDragCenX0 = 0.0, gDragCenY0 = 0.0;          // frame centre at PenDown
    OfxPointD gDragHandlePt = { 0.0, 0.0 };             // resize handle grabbed, shape space
    OfxPointD gDragOppPt = { 0.0, 0.0 };                // opposite handle, shape space
    bool   gDragMoveX = false, gDragMoveY = false;      // resize axes for DM_Resize
    double gDragRotDeg0 = 0.0;                          // shapeRotation at PenDown
    OfxPointD gDragCenterDisp = { 0.0, 0.0 };           // rotation pivot on screen

    double gCornerR = 0.0;                             // global corner radius, canonical pixels
    double gCornerSmooth = 0.0;                        // corner smoothing, 0..1
    std::vector<double> gCornerMul;                    // per-corner radii
    TrackBlend gTrack;                                 // shape keyframes at current time
    bool gTrackActive = false;                         // animated shape is view only
};

static OverlayState gState;
static std::map<const void *, OverlayState> gOverlayStates;
// Resolve has one active canvas selection. Geometry state remains per node;
// this pointer only decides which node's handles are emphasized.
static const void *gSelectedInstance = nullptr;

static void cancelDrag(OverlayState &state)
{
    state.gDragMode = DM_None;
    state.gDragIndex = -1;
    state.gDragEdge = -1;
}

#define gDragIndex (gState.gDragIndex)
#define gSlots (gState.gSlots)
#define gSlotMode (gState.gSlotMode)
#define gPoints (gState.gPoints)
#define gOffX (gState.gOffX)
#define gOffY (gState.gOffY)
#define gOffXPct (gState.gOffXPct)
#define gOffYPct (gState.gOffYPct)
#define gScaleX (gState.gScaleX)
#define gScaleY (gState.gScaleY)
#define gWidthPct (gState.gWidthPct)
#define gHeightPct (gState.gHeightPct)
#define gCenX (gState.gCenX)
#define gCenY (gState.gCenY)
#define gFrameExt (gState.gFrameExt)
#define gRotCos (gState.gRotCos)
#define gRotSin (gState.gRotSin)
#define gRotDeg (gState.gRotDeg)
#define gResizeMode (gState.gResizeMode)
#define gCropMode (gState.gCropMode)
#define gAddPointMode (gState.gAddPointMode)
#define gEdgeEditMode (gState.gEdgeEditMode)
#define gShowHandles (gState.gShowHandles)
#define gLockProp (gState.gLockProp)
#define gControllerLabels (gState.gControllerLabels)
#define gControllerSize (gState.gControllerSize)
#define gControllerPos (gState.gControllerPos)
#define gControllerOpacity (gState.gControllerOpacity)
#define gBtnUnitX (gState.gBtnUnitX)
#define gBtnUnitY (gState.gBtnUnitY)
#define gViewOriginValid (gState.gViewOriginValid)
#define gViewOriginX (gState.gViewOriginX)
#define gViewOriginY (gState.gViewOriginY)
#define gViewOriginPsX (gState.gViewOriginPsX)
#define gViewOriginPsY (gState.gViewOriginPsY)
#define gViewAnchorX (gState.gViewAnchorX)
#define gViewAnchorY (gState.gViewAnchorY)
#define gDragMode (gState.gDragMode)
#define gDragEdge (gState.gDragEdge)
#define gDragStartShape (gState.gDragStartShape)
#define gDragStartRaw (gState.gDragStartRaw)
#define gDragStartPoints (gState.gDragStartPoints)
#define gDragOffXPct0 (gState.gDragOffXPct0)
#define gDragOffYPct0 (gState.gDragOffYPct0)
#define gDragWidthPct0 (gState.gDragWidthPct0)
#define gDragHeightPct0 (gState.gDragHeightPct0)
#define gDragScaleX0 (gState.gDragScaleX0)
#define gDragScaleY0 (gState.gDragScaleY0)
#define gDragOffX0 (gState.gDragOffX0)
#define gDragOffY0 (gState.gDragOffY0)
#define gDragRotCos0 (gState.gDragRotCos0)
#define gDragRotSin0 (gState.gDragRotSin0)
#define gDragCenX0 (gState.gDragCenX0)
#define gDragCenY0 (gState.gDragCenY0)
#define gDragHandlePt (gState.gDragHandlePt)
#define gDragOppPt (gState.gDragOppPt)
#define gDragMoveX (gState.gDragMoveX)
#define gDragMoveY (gState.gDragMoveY)
#define gDragRotDeg0 (gState.gDragRotDeg0)
#define gDragCenterDisp (gState.gDragCenterDisp)
#define gCornerR (gState.gCornerR)
#define gCornerSmooth (gState.gCornerSmooth)
#define gCornerMul (gState.gCornerMul)
#define gTrack (gState.gTrack)
#define gTrackActive (gState.gTrackActive)

namespace {

class OverlayStateGuard {
public:
    explicit OverlayStateGuard(const void *inst) : inst_(inst), active_(inst != nullptr)
    {
        if (!active_) return;
        auto it = gOverlayStates.find(inst_);
        if (it != gOverlayStates.end()) gState = it->second;
        else gState = OverlayState{};
    }
    ~OverlayStateGuard()
    {
        if (active_) gOverlayStates[inst_] = gState;
    }
    void restoreState(const OverlayState &state)
    {
        gState = state;
    }
private:
    const void *inst_;
    bool active_;
};

const void *overlayInstance(OfxPropertySetHandle inArgs, const void *handle)
{
    void *inst = nullptr;

    // In an OverlayInteractV2 callback, handle is an OfxInteractHandle, not
    // an OfxImageEffectHandle. Resolve, like the OpenFX DrawSuite example,
    // exposes the owning effect through the interact's property set. Falling
    // back to handle here makes different actions use different state keys,
    // which can strand a drag and hide the toolbar after a click.
    if (gPropHost && gInteractHost && handle) {
        OfxPropertySetHandle interactProps = nullptr;
        if (gInteractHost->interactGetPropertySet((OfxInteractHandle) handle, &interactProps) == kOfxStatOK &&
            interactProps) {
            gPropHost->propGetPointer(interactProps, kOfxPropEffectInstance, 0, &inst);
        }
    }
    if (!inst && gPropHost && inArgs)
        gPropHost->propGetPointer(inArgs, kOfxPropEffectInstance, 0, &inst);

    // Never return the interact handle as an effect instance. If a host does
    // not provide either property, the action must be ignored rather than
    // accidentally reading another effect's overlay state.
    return inst;
}

} // namespace

void overlayClearInstance(const void *inst)
{
    if (!inst) return;
    gOverlayStates.erase(inst);
    clearVisibility(inst);
    if (gSelectedInstance == inst) gSelectedInstance = nullptr;
}

static void selectOverlayInstance(const void *inst)
{
    if (!inst || gSelectedInstance == inst) return;
    if (gSelectedInstance) {
        auto old = gOverlayStates.find(gSelectedInstance);
        if (old != gOverlayStates.end()) cancelDrag(old->second);
    }
    gSelectedInstance = inst;
}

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

// Normal Resize mode is the Figma-style whole-shape transform. Vertex editing
// is an explicit advanced mode: Add Point, Crop/legacy Edge, or Resize off.
// This keeps ordinary transform clicks from grabbing a vertex by accident.
static bool pointEditMode()
{
    return gAddPointMode || gEdgeEditMode || gCropMode || !gResizeMode;
}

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

// Inverse of the transform captured by beginDrag. Unlike displayToShape, this
// never reads parameters written by the current drag.
static OfxPointD displayToShapeDragged(const OfxPointD &d)
{
    ShapeTransform transform;
    transform.offsetX = gDragOffX0;
    transform.offsetY = gDragOffY0;
    transform.centerX = gDragCenX0;
    transform.centerY = gDragCenY0;
    transform.scaleX = gDragScaleX0;
    transform.scaleY = gDragScaleY0;
    transform.rotationCos = gDragRotCos0;
    transform.rotationSin = gDragRotSin0;
    return displayToShapePoint(d, transform);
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
    gDragOffX0 = gOffX;
    gDragOffY0 = gOffY;
    gDragRotCos0 = gRotCos;
    gDragRotSin0 = gRotSin;
    gDragCenX0 = gCenX;
    gDragCenY0 = gCenY;
}
static void endDrag()
{
    gDragMode = DM_None;
    gDragIndex = -1;
    gDragEdge = -1;
}

// (Parameter read/write helpers live in ParamValues.cpp - see ParamValues.h.)

// Draw one small square handle (line loop) centered on a display position.
static void drawSquareHandle(OfxDrawContextHandle ctx, const OfxPointD &c, double half)
{
    OfxPointD sq[4] = { { c.x - half, c.y - half }, { c.x + half, c.y - half },
                        { c.x + half, c.y + half }, { c.x - half, c.y + half } };
    gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, sq, 4);
}

// One small on-screen control button, in display (screen-trivial) space.
struct OverlayRect { double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0; };

// A meaningful zoom change is different from an ordinary click. Resolve can
// report slightly different viewport coordinates on successive pen events;
// relearning the origin on every event made the toolbar drift with the mouse.
static bool viewScaleChanged(double oldScale, double newScale)
{
    if (oldScale <= 0.0 || newScale <= 0.0)
        return true;
    return std::fabs(newScale - oldScale) / std::max(oldScale, newScale) > 0.05;
}

// Learn the viewer viewport's bottom-left corner (canonical coords) from
// canonical = origin + viewportPx * pixelScale. Keep that origin stable during
// ordinary clicks. Relearn only for the first event or a real zoom change;
// overlayButtonRects handles the interim zoom correction until then.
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
    if (gViewOriginValid &&
        !viewScaleChanged(gViewOriginPsX, ps[0]) &&
        !viewScaleChanged(gViewOriginPsY, ps[1]))
        return;
    gViewOriginX = pen[0] - vp[0] * ps[0];
    gViewOriginY = pen[1] - vp[1] * ps[1];
    gViewOriginPsX = ps[0];
    gViewOriginPsY = ps[1];
    gViewAnchorX = pen[0];
    gViewAnchorY = pen[1];
    gViewOriginValid = true;
}

// The control box uses a clean two-row layout: five 96x36 cells on the
// first row and four centred cells on the second. Short labels leave room
// for readable text without squeezing ON/OFF into every button. The default
// position is pinned to the viewer's bottom-left, independent of shape/click.
// Controller position 1/2 remains available for the optional shape-relative
// layouts. pts are DISPLAY-space points (only needed for those layouts).
static bool overlayButtonRects(const std::vector<OfxPointD> &dispPts, double psx, double psy,
                               OverlayRect out[9], OverlayRect *panelOut)
{
    if (psx <= 0.0 || psy <= 0.0)
        return false;
    BBox b = bboxOf(dispPts);
    if (gControllerPos != 0 && !b.valid)
        return false;
    const double S = std::max(50.0, std::min(200.0, gControllerSize)) / 100.0;
    // Compact toolbar geometry: 96x36 cells, 94x34 faces (2px gaps).
    const double unitX = psx * S, unitY = psy * S;
    gBtnUnitX = unitX;
    gBtnUnitY = unitY;
    const double strideW = (gControllerLabels ? 96.0 : 36.0) * unitX;
    const double strideH = 36.0 * unitY;
    const double faceW = strideW - 2.0 * unitX, faceH = strideH - 2.0 * unitY;
    const double panelW = 5.0 * strideW, panelH = 2.0 * strideH;
    const double marginX = 8.0 * psx, marginY = 8.0 * psy;

    double x = marginX, y = marginY;
    if (gControllerPos == 1) {          // below the shape (south), left-aligned
        x = b.x0;
        y = b.y0 - marginY - panelH;
    } else if (gControllerPos == 2) {   // above the shape (north), left-aligned
        x = b.x0;
        y = b.y1 + marginY;
    } else if (gViewOriginValid) {
                                        // Pinned to the viewer corner. If zoom changed
                                        // since the corner was learned (mouse wheel, no
                                        // pen event needed), extrapolate about the last
                                        // reference point. Ordinary clicks do not move
                                        // this origin because cacheViewOrigin keeps it stable.
        double ox = gViewOriginX, oy = gViewOriginY;
        if (gViewOriginPsX > 0.0 && viewScaleChanged(gViewOriginPsX, psx))
            ox = gViewAnchorX - (gViewAnchorX - gViewOriginX) * (psx / gViewOriginPsX);
        if (gViewOriginPsY > 0.0 && viewScaleChanged(gViewOriginPsY, psy))
            oy = gViewAnchorY - (gViewAnchorY - gViewOriginY) * (psy / gViewOriginPsY);
        x = ox + marginX;
        y = oy + marginY;
    } else {                            // before the first pen event: use the frame's
                                        // bottom-left, never a click/shape-relative anchor
        x = marginX;
        y = marginY;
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
    for (int i = 0; i < 9; ++i) {
        int row = i / 5;                // row 0 = top row (display Y is up)
        int col = i % 5;
        // Five buttons on top, four centred underneath, like a compact
        // toolbar rather than a large block covering the shape.
        double rowOffset = (row == 1) ? 0.5 * strideW : 0.0;
        out[i].x0 = x + rowOffset + col * strideW;
        out[i].x1 = out[i].x0 + faceW;
        out[i].y0 = y + (1 - row) * strideH;
        out[i].y1 = out[i].y0 + faceH;
    }
    return true;
}

// Compatibility fallback lettering for hosts without OfxDrawSuiteV1::drawText.
// Resolve uses the native text renderer above instead. This tiny 5x7 bitmap
// font is retained only so older hosts still get readable button labels.
static const unsigned char *toolbarGlyph(char c)
{
    static const unsigned char blank[7] = { 0, 0, 0, 0, 0, 0, 0 };
    if (c >= 'a' && c <= 'z')
        c = (char) (c - 'a' + 'A');
    switch (c) {
    case 'A': { static const unsigned char p[7] = { 14, 17, 17, 31, 17, 17, 17 }; return p; }
    case 'B': { static const unsigned char p[7] = { 30, 17, 17, 30, 17, 17, 30 }; return p; }
    case 'C': { static const unsigned char p[7] = { 14, 17, 16, 16, 16, 17, 14 }; return p; }
    case 'D': { static const unsigned char p[7] = { 30, 17, 17, 17, 17, 17, 30 }; return p; }
    case 'E': { static const unsigned char p[7] = { 31, 16, 16, 30, 16, 16, 31 }; return p; }
    case 'F': { static const unsigned char p[7] = { 31, 16, 16, 30, 16, 16, 16 }; return p; }
    case 'G': { static const unsigned char p[7] = { 14, 17, 16, 23, 17, 17, 14 }; return p; }
    case 'I': { static const unsigned char p[7] = { 31, 4, 4, 4, 4, 4, 31 }; return p; }
    case 'K': { static const unsigned char p[7] = { 17, 9, 20, 24, 20, 9, 17 }; return p; }
    case 'L': { static const unsigned char p[7] = { 16, 16, 16, 16, 16, 16, 31 }; return p; }
    case 'M': { static const unsigned char p[7] = { 17, 27, 21, 21, 17, 17, 17 }; return p; }
    case 'N': { static const unsigned char p[7] = { 17, 25, 21, 19, 17, 17, 17 }; return p; }
    case 'O': { static const unsigned char p[7] = { 14, 17, 17, 17, 17, 17, 14 }; return p; }
    case 'P': { static const unsigned char p[7] = { 30, 17, 17, 30, 16, 16, 16 }; return p; }
    case 'R': { static const unsigned char p[7] = { 30, 17, 17, 30, 20, 18, 17 }; return p; }
    case 'S': { static const unsigned char p[7] = { 15, 16, 16, 14, 1, 1, 30 }; return p; }
    case 'T': { static const unsigned char p[7] = { 31, 4, 4, 4, 4, 4, 4 }; return p; }
    case 'U': { static const unsigned char p[7] = { 17, 17, 17, 17, 17, 17, 14 }; return p; }
    case 'V': { static const unsigned char p[7] = { 17, 17, 17, 17, 17, 10, 4 }; return p; }
    case 'X': { static const unsigned char p[7] = { 17, 17, 10, 4, 10, 17, 17 }; return p; }
    case 'Z': { static const unsigned char p[7] = { 31, 1, 2, 4, 8, 16, 31 }; return p; }
    case '+': { static const unsigned char p[7] = { 0, 4, 4, 31, 4, 4, 0 }; return p; }
    case '-': { static const unsigned char p[7] = { 0, 0, 0, 31, 0, 0, 0 }; return p; }
    default:    return blank;
    }
}

// Draw `label` centred in button rect r, BgRemover-style. gBtnUnitX/Y
// (set by overlayButtonRects) convert toolbar pixels to canonical units:
// the face is 94x34 toolbar pixels with labels on, 34x34 in icon-only mode.
static void drawButtonText(OfxDrawContextHandle ctx, const char *label, const OverlayRect &r)
{
    const int len = (int) std::strlen(label);
    if (len <= 0)
        return;

    // Resolve's native text renderer is substantially more readable than a
    // bitmap font and avoids hundreds of tiny rectangle draw calls per frame.
    // Use it whenever the host provides it; the bitmap path below is only a
    // compatibility fallback for older DrawSuite implementations.
    if (gDrawHost->drawText) {
        OfxPointD center = { (r.x0 + r.x1) * 0.5, (r.y0 + r.y1) * 0.5 };
        const OfxStatus textStatus = gDrawHost->drawText(
            ctx, label, &center,
            kOfxDrawTextAlignmentCenterH | kOfxDrawTextAlignmentCenterV);
        if (textStatus == kOfxStatOK)
            return;
    }

    const double unitX = gBtnUnitX, unitY = gBtnUnitY;
    if (unitX <= 0.0 || unitY <= 0.0)
        return;
    const double faceWpx = (r.x1 - r.x0) / unitX;
    const double faceHpx = (r.y1 - r.y0) / unitY;
    const double availW = faceWpx - 6.0;
    if (availW < 1.0)
        return;
    double scale = 2.0;                                                     // larger, readable labels
    scale = std::min(scale, availW / (len * 6 - 1));
    scale = std::min(scale, (faceHpx - 4.0) / 7.0);
    if (scale <= 0.05)
        return;
    const double textW = (len * 6 - 1) * scale;
    const double left = r.x0 + ((faceWpx - textW) * 0.5) * unitX;
    const double bottom = r.y0 + ((faceHpx - 7.0 * scale) * 0.5) * unitY;
    for (int k = 0; k < len; ++k) {
        const unsigned char *rows = toolbarGlyph(label[k]);
        for (int row = 0; row < 7; ++row) {
            for (int colrt = 0; colrt < 5; ++colrt) {
                if (!(rows[row] & (1u << (4 - colrt))))
                    continue;
                const double x1 = left + (k * 6 + colrt) * scale * unitX;
                const double y1 = bottom + (6 - row) * scale * unitY;
                OfxPointD cell[2] = { { x1, y1 }, { x1 + scale * unitX, y1 + scale * unitY } };
                gDrawHost->draw(ctx, kOfxDrawPrimitiveRectangle, cell, 2);
            }
        }
    }
}

// Draw the control box exactly like the AI Background Remover toolbar
// (its drawToolbar): dark blue-gray faces (0.045, 0.055, 0.07), 2px
// borders - yellow (1, 0.8, 0.1) for a toggle that is ON, grey-blue
// (0.65, 0.7, 0.75) otherwise - and no enclosing panel rectangle.
// Text colours follow that toolbar's rules: green (0.35, 1, 0.45) for
// the ON toggles (its add-type buttons), red (1, 0.4, 0.4) for RESET
// (its remove-type buttons), white otherwise. The Controller opacity
// slider scales every alpha, as before.
static void drawOverlayButtons(OfxDrawContextHandle ctx, const OverlayRect r[9], const OverlayRect *panel)
{
    (void) panel;   // like BgRemover, there is no panel behind the buttons
    const bool on[9] = { gResizeMode, gCropMode, gAddPointMode,
                         gEdgeEditMode, gLockProp, gShowHandles,
                         gControllerLabels, false, false };
    static const char *baseNames[9] = { "RESIZE", "CROP", "ADD PT",
                                        "EDGE", "LOCK", "GUIDES",
                                        "LABELS", "RESET", "CENTER" };
    const float op = (float) std::max(0.2, std::min(1.0, gControllerOpacity / 100.0));
    OfxRGBAColourF white  = { 1.00f, 1.00f, 1.00f, op };
    OfxRGBAColourF green  = { 0.35f, 1.00f, 0.45f, op };
    OfxRGBAColourF red    = { 1.00f, 0.40f, 0.40f, op };
    OfxRGBAColourF yellow = { 1.00f, 0.80f, 0.10f, op };
    OfxRGBAColourF border = { 0.65f, 0.70f, 0.75f, op };
    OfxRGBAColourF face   = { 0.045f, 0.055f, 0.07f, op };

    for (int i = 0; i < 9; ++i) {
        const bool isOn = (i < 7 && on[i]);
        OfxPointD corners[2] = { { r[i].x0, r[i].y0 }, { r[i].x1, r[i].y1 } };
        gDrawHost->setColour(ctx, &face);
        gDrawHost->draw(ctx, kOfxDrawPrimitiveRectangle, corners, 2);

        OfxPointD edge[4] = { { r[i].x0, r[i].y0 }, { r[i].x1, r[i].y0 },
                              { r[i].x1, r[i].y1 }, { r[i].x0, r[i].y1 } };
        gDrawHost->setColour(ctx, isOn ? &yellow : &border);
        gDrawHost->setLineWidth(ctx, 1.0f);
        gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, edge, 4);

        // Short names keep every label readable. Toggle state is conveyed by
        // the yellow border and green text instead of squeezing ON/OFF into
        // the button. Icon-only mode uses a single-letter shortcut.
        static const char *shortNames[9] = { "R", "C", "+", "E", "L", "G", "T", "R", "C" };
        const char *label = gControllerLabels ? baseNames[i] : shortNames[i];
        gDrawHost->setColour(ctx, (i == 7) ? &red : (isOn ? &green : &white));
        drawButtonText(ctx, label, r[i]);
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
    OfxRGBAColourF rim   = { 0.62f, 0.64f, 0.68f, 1.0f };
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

// The animated outline in display space, shared by Draw and PenDown so the
// viewer toolbar is both drawn and hit-tested at the same positions.
static std::vector<OfxPointD> trackOutlineDisplay()
{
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
    if (gTrack.hold) {
        std::vector<double> rr = gTrack.ra;
        return roundCornersSmooth(ta, 100.0, gCornerSmooth, &rr);
    }
    return morph::morphOutline(ta, gTrack.ra, tb, gTrack.rb, gTrack.t, false);
}

// Refresh gPoints, gSlots and the transform values from this effect instance's parameters.
static bool loadPolygonParam(OfxPropertySetHandle inArgs, const void *inst)
{
    if (!inst)
        return false;

    OfxParamSetHandle paramSet = nullptr;
    gEffectHost->getParamSet((OfxImageEffectHandle) inst, &paramSet);
    if (!paramSet)
        return false;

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
    const ParamValues vals(paramSet, t);
    gOffXPct = vals.getDouble(pname::kOffsetX, 0.0);
    gOffYPct = vals.getDouble(pname::kOffsetY, 0.0);
    gOffX = gOffXPct * ext[0] / 100.0;
    gOffY = gOffYPct * ext[1] / 100.0;

    // Uniform Scale x the separate Width / Height sliders.
    double sv = vals.getDouble(pname::kShapeScale, 100.0);
    gWidthPct = vals.getDouble(pname::kShapeWidth, 100.0);
    gHeightPct = vals.getDouble(pname::kShapeHeight, 100.0);
    double suni = (sv > 0.0) ? sv / 100.0 : 1.0;
    gScaleX = suni * ((gWidthPct > 0.0) ? gWidthPct / 100.0 : 1.0);
    gScaleY = suni * ((gHeightPct > 0.0) ? gHeightPct / 100.0 : 1.0);

    double rdeg = vals.getDouble(pname::kShapeRotation, 0.0);
    double rrad = rdeg * 3.14159265358979323846 / 180.0;
    gRotDeg = rdeg;
    gRotCos = std::cos(rrad);
    gRotSin = std::sin(rrad);
    gCenX = ext[0] * 0.5;
    gCenY = ext[1] * 0.5;

    // Corner radius (percent of frame height) at this time, in canonical pixels.
    double crv = vals.getDouble(pname::kCornerRadius, 0.0);
    gCornerR = (crv > 0.0) ? crv * ext[1] / 100.0 : 0.0;

    double smv = vals.getDouble(pname::kCornerSmoothing, 0.0);
    gCornerSmooth = std::max(0.0, std::min(1.0, smv / 100.0));

    // Viewer modes and button-bar adjustments (Viewer controls group).
    // Read every value at the action's time so keyframed values and the
    // Inspector cannot disagree with the canvas.
    {
        bool bv = true;
        if (vals.readBool(pname::kResizeMode, bv)) gResizeMode = bv;
        bv = false;
        if (vals.readBool(pname::kCropMode, bv)) gCropMode = bv;
        bv = false;
        if (vals.readBool(pname::kAddPointMode, bv)) gAddPointMode = bv;
        bv = false;
        if (vals.readBool(pname::kEdgeEditMode, bv)) gEdgeEditMode = bv;
        bv = true;
        if (vals.readBool(pname::kShowHandles, bv)) gShowHandles = bv;
        bv = false;
        if (vals.readBool(pname::kLockProportions, bv)) gLockProp = bv;
        bv = true;
        if (vals.readBool(pname::kControllerLabels, bv)) gControllerLabels = bv;

        double dv = 100.0;
        if (vals.readDouble(pname::kControllerSize, dv))
            gControllerSize = std::max(50.0, std::min(200.0, dv));
        int iv = 0;
        if (vals.readInt(pname::kControllerPos, iv))
            gControllerPos = std::max(0, std::min(2, iv));
        dv = 90.0;
        if (vals.readDouble(pname::kControllerOpacity, dv))
            gControllerOpacity = std::max(20.0, std::min(100.0, dv));
    }

    syncShapeTrack(paramSet);   // keep the text copy of the Shape dropdown's keyframes up to date
    gTrackActive = trackBlend(paramSet, t, ext[0], ext[1], gTrack);
    if (gTrackActive) {
        gDragMode = DM_None;
        gDragIndex = -1;
    }
    syncVisibility(paramSet, inst, gSlots, t);
    readCornerMultipliers(paramSet, t, gSlots, gCornerMul);
    for (double &m : gCornerMul)
        m *= ext[1] / 100.0;   // percent of frame height -> canvas units: each value is that corner's own radius
    return true;
}

// V2 overlay entry point: draws with the host's DrawSuite instead of OpenGL.
OfxStatus overlayMainV2(const char *action, const void *handle,
                        OfxPropertySetHandle inArgs, OfxPropertySetHandle /*outArgs*/)
{
    if (strcmp(action, kOfxActionCreateInstance) == 0 ||
        strcmp(action, kOfxActionDestroyInstance) == 0) {
        char actionLine[256];
        snprintf(actionLine, sizeof(actionLine), "overlayV2: %s", action);
        logLine(actionLine);

        // These callbacks belong to an interact, not to the effect itself.
        // Keep the effect's state alive (the effect destroy action clears it),
        // but cancel a drag if its viewer disappears halfway through a gesture.
        const void *effectInst = overlayInstance(inArgs, handle);
        if (effectInst) {
            auto it = gOverlayStates.find(effectInst);
            if (it != gOverlayStates.end())
                cancelDrag(it->second);
        }
        return kOfxStatOK;
    }

    if (strcmp(action, kOfxActionDescribe) == 0)
        return kOfxStatOK;

    // Every action below reads parameters through the suites.
    if (!gPropHost || !gEffectHost || !gParamHost)
        return kOfxStatReplyDefault;

    const void *inst = overlayInstance(inArgs, handle);
    if (!inst) {
        logLine("overlay: could not resolve the effect instance");
        return kOfxStatReplyDefault;
    }
    OverlayStateGuard stateGuard(inst);

    // Resolve's focus follows the node under the pointer. Keep the overlay
    // selection in step even when another effect owns the pen events.
    if (strcmp(action, kOfxInteractActionGainFocus) == 0) {
        if (!inst) return kOfxStatReplyDefault;
        selectOverlayInstance(inst);
        return kOfxStatOK;
    }
    if (strcmp(action, kOfxInteractActionLoseFocus) == 0) {
        // Resolve can move focus to the Inspector or another panel during a
        // canvas click. That must not deselect the shape or make its overlay
        // disappear. A different instance that gains focus will select itself.
        if (gSelectedInstance == inst)
            cancelDrag(gState);
        return kOfxStatOK;
    }

    // ---------------------------------------------------------------- Draw
    if (strcmp(action, kOfxInteractActionDraw) == 0 && gDrawHost) {
        // The draw context is passed to us as a property of the Draw action.
        void *ctxPtr = nullptr;
        gPropHost->propGetPointer(inArgs, kOfxInteractPropDrawContext, 0, &ctxPtr);
        OfxDrawContextHandle ctx = (OfxDrawContextHandle) ctxPtr;
        if (!gSelectedInstance && inst) gSelectedInstance = inst;
        const bool canvasSelected = gSelectedInstance == inst;

        if (!loadPolygonParam(inArgs, inst)) {
            logLine("draw: could not load effect parameters");
            return kOfxStatReplyDefault;
        }

        // Shape keyframes in use: show the animated outline only. Picking Custom in the Shape dropdown
        // gives you the points back to edit.
        if (gTrackActive) {
            std::vector<OfxPointD> mo = trackOutlineDisplay();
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
            // The blended outline is view-only, but its viewer mode buttons
            // remain available even while the outline is empty or animating.
            if (canvasSelected) {
                double ps[2] = { 1.0, 1.0 };
                gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &ps[0]);
                gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &ps[1]);
                OverlayRect rects[9], panel;
                if (overlayButtonRects(mo, ps[0], ps[1], rects, &panel))
                    drawOverlayButtons(ctx, rects, &panel);
            }
            return kOfxStatOK;
        }

        // Draw the shape where the render puts it. The guard moves the points now and
        // moves them back automatically when Draw ends, at any return.
        struct ShiftGuard {
            OverlayStateGuard &guard;
            OverlayState saved;
            explicit ShiftGuard(OverlayStateGuard &g) : guard(g), saved(gState)
            {
                for (OfxPointD &p : gPoints)
                    p = shapeToDisplay(p);
            }
            ~ShiftGuard() { guard.restoreState(saved); }
        } shiftGuard(stateGuard);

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
        if (canvasSelected && gPoints.size() >= 2 && gShowHandles) {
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
                    OfxRGBAColourF boxCol = { 0.55f, 0.57f, 0.62f, 0.95f };
                    gDrawHost->setColour(ctx, &boxCol);
                    gDrawHost->setLineWidth(ctx, 1.0f);
                    gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, bc, 4);
                }

                double half = 5.0 * pscale[0];    // ~10 screen px square handle
                OfxRGBAColourF hdFill = { 0.06f, 0.06f, 0.08f, 0.96f };
                OfxRGBAColourF hdEdge = { 0.62f, 0.64f, 0.68f, 1.0f };
                gDrawHost->setColour(ctx, &hdFill);
                gDrawHost->setLineWidth(ctx, 1.0f);
                if (gResizeMode && !gCropMode) {
                    for (int i = 0; i < 8; ++i)
                        drawSquareHandle(ctx, disp[i], half);
                    gDrawHost->setColour(ctx, &hdEdge);
                    gDrawHost->setLineWidth(ctx, 1.0f);
                    for (int i = 0; i < 8; ++i)
                        drawSquareHandle(ctx, disp[i], half);
                }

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
                    if (gResizeMode && !gCropMode) {
                        double avgPs = (pscale[0] + pscale[1]) * 0.5;
                        OfxPointD rot = rotationHandleDisplay(centerDisp, disp[5], avgPs);
                        OfxPointD stem[2] = { disp[5], rot };
                        OfxRGBAColourF stemCol = { 0.55f, 0.57f, 0.62f, 0.95f };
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

                // Diamonds on edge midpoints: Crop (or the legacy Edge edit
                // checkbox / Ctrl) exposes one independent edge at a time.
                if (gPoints.size() >= 3 && (gCropMode || gEdgeEditMode || ctrlHeld())) {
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

        // Small dots are an advanced point-editing aid. In normal Resize mode
        // keep the viewer clean: just the shape and its transform controller.
        if (canvasSelected && pointEditMode()) {
            for (size_t i = 0; i < gPoints.size(); ++i)
                drawPointMarker(ctx, gPoints[i], 5.0 * pscale[0], 5.0 * pscale[1],
                                gDragIndex == (int) i);
        }

        // Colourful on-screen control panel for the selected effect. Keep it
        // visible with guides off and while a drag is in progress: hiding it
        // on PenDown makes the toolbar appear to vanish during normal clicks.
        if (canvasSelected) {
            OverlayRect rects[9], panel;
            if (overlayButtonRects(gPoints, pscale[0], pscale[1], rects, &panel))
                drawOverlayButtons(ctx, rects, &panel);
        }

        return kOfxStatOK;
    }

    // ------------------------------------------------------------- PenDown
    if (strcmp(action, kOfxInteractActionPenDown) == 0) {
        cacheViewOrigin(inArgs);
        if (!loadPolygonParam(inArgs, inst))
            return kOfxStatReplyDefault;

        // The clicked instance owns this gesture immediately. In particular,
        // do not swallow the first drag while Resolve is changing focus: that
        // makes the shape feel as though it vanished or ignores the click.
        if (inst) selectOverlayInstance(inst);

        double penArr[2] = { 0.0, 0.0 };
        double scale[2] = { 1.0, 1.0 };
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 0, &penArr[0]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 1, &penArr[1]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &scale[0]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &scale[1]);
        OfxPointD rawPen{ penArr[0], penArr[1] };
        OfxPointD pen = displayToShape(rawPen);   // shape space
        // Hit-test in display space, exactly where the handles are drawn.
        // Canonical-space hit tests become wrong after rotation/non-uniform scale.
        std::vector<OfxPointD> dispPoints = gPoints;
        for (OfxPointD &p : dispPoints)
            p = shapeToDisplay(p);

        gDragIndex = -1;
        endDrag();
        if (gPoints.empty() && !gTrackActive) {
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
            std::vector<OfxPointD> dispPts;
            if (gTrackActive) {
                dispPts = trackOutlineDisplay();
            } else {
                dispPts = gPoints;
                for (OfxPointD &p : dispPts)
                    p = shapeToDisplay(p);
            }
            OverlayRect rects[9], panel;
            if (overlayButtonRects(dispPts, scale[0], scale[1], rects, &panel)) {
                for (int i = 0; i < 9; ++i) {
                    if (rawPen.x >= rects[i].x0 && rawPen.x <= rects[i].x1 &&
                        rawPen.y >= rects[i].y0 && rawPen.y <= rects[i].y1) {
                        void *binst = nullptr;
                        gPropHost->propGetPointer(inArgs, kOfxPropEffectInstance, 0, &binst);
                        if (binst) {
                            OfxParamSetHandle bps = nullptr;
                            gEffectHost->getParamSet((OfxImageEffectHandle) binst, &bps);
                            double bt = 0.0;
                            gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &bt);
                            const ParamValues bvals(bps, bt);
                            gParamHost->paramEditBegin(bps, "Viewer button");
                            if (i < 7) {
                                const char *names[7] = {
                                    pname::kResizeMode, pname::kCropMode, pname::kAddPointMode,
                                    pname::kEdgeEditMode, pname::kLockProportions,
                                    pname::kShowHandles, pname::kControllerLabels
                                };
                                bool cur[7] = {
                                    gResizeMode, gCropMode, gAddPointMode, gEdgeEditMode,
                                    gLockProp, gShowHandles, gControllerLabels
                                };
                                const bool next = !cur[i];
                                bvals.setBool(names[i], next);
                                // Update the local view immediately; the next Draw
                                // reads the same value back from the host.
                                if (i == 0) gResizeMode = next;
                                else if (i == 1) gCropMode = next;
                                else if (i == 2) gAddPointMode = next;
                                else if (i == 3) gEdgeEditMode = next;
                                else if (i == 4) gLockProp = next;
                                else if (i == 5) gShowHandles = next;
                                else gControllerLabels = next;
                            } else if (i == 7) {   // RESET: transforms back to defaults
                                bvals.setDouble(pname::kShapeScale, 100.0);
                                bvals.setDouble(pname::kShapeWidth, 100.0);
                                bvals.setDouble(pname::kShapeHeight, 100.0);
                                bvals.setDouble(pname::kShapeRotation, 0.0);
                                bvals.setDouble(pname::kOffsetX, 0.0);
                                bvals.setDouble(pname::kOffsetY, 0.0);
                            } else {               // CENTER: offsets to zero
                                bvals.setDouble(pname::kOffsetX, 0.0);
                                bvals.setDouble(pname::kOffsetY, 0.0);
                            }
                            gParamHost->paramEditEnd(bps);
                            logLine(i < 7 ? "viewer button: toggle updated"
                                   : i == 7 ? "viewer button: transform reset"
                                            : "viewer button: shape centred");
                        }
                        return kOfxStatOK;
                    }
                }
            }
        }

        if (gTrackActive) {          // shape keyframes: geometry is view only
            return kOfxStatOK;
        }

        // Alt held: delete the grabbed point by removing its slot from order. Never add one.
        // (Windows-only check kept from the original code; extended to Ctrl below.)
        {
            bool altHeld = keyHeldWin(VK_MENU);
            if (altHeld && gSlotMode) {
                double radius = 12.0 * std::max(scale[0], 1e-9);
                int hit = -1;
                for (size_t i = 0; i < dispPoints.size(); ++i) {
                    double dx = dispPoints[i].x - rawPen.x;
                    double dy = dispPoints[i].y - rawPen.y;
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
                        writeOrderOnly((OfxImageEffectHandle) dinst, restOrd.c_str(), inArgs);
                    char dl[64];
                    snprintf(dl, sizeof(dl), "slot point deleted: %d left", (int) rest.size());
                    logLine(dl);
                }
                return kOfxStatOK;
            }
        }

        if (!gSlotMode)
            return kOfxStatOK;

        BBox bb = bboxOf(gPoints);
        const bool ctrl = ctrlHeld();
        const bool edgeMode = gCropMode || gEdgeEditMode || ctrl;

        // ---- 1) Rotation handle (above the box, transform-controller style)
        // Crop takes precedence on a shared edge midpoint.
        if (!gCropMode && gResizeMode && gShowHandles && bb.valid && gPoints.size() >= 2) {
            OfxPointD centerDisp = shapeToDisplay(OfxPointD{ (bb.x0 + bb.x1) * 0.5, (bb.y0 + bb.y1) * 0.5 });
            OfxPointD topMidDisp = shapeToDisplay(OfxPointD{ (bb.x0 + bb.x1) * 0.5, bb.y1 });
            double avgPs = (scale[0] + scale[1]) * 0.5;
            OfxPointD rot = rotationHandleDisplay(centerDisp, topMidDisp, avgPs);
            double rdx = rawPen.x - rot.x, rdy = rawPen.y - rot.y;
            double rrad2 = 12.0 * avgPs;
            if (rdx * rdx + rdy * rdy <= rrad2 * rrad2) {
                beginDrag(DM_Rotate, pen, rawPen);
                gDragRotDeg0 = gRotDeg;
                // Figma-style rotation uses the shape's bounding-box centre as
                // the pivot, not the frame centre. Offset compensation below
                // keeps that pivot fixed while Rotation changes.
                gDragCenterDisp = shapeToDisplay(OfxPointD{
                    (bb.x0 + bb.x1) * 0.5, (bb.y0 + bb.y1) * 0.5 });
                return kOfxStatOK;
            }
        }

        // ---- 2) Bounding-box resize handles ------------------------------
        if (!gCropMode && gResizeMode && bb.valid && gPoints.size() >= 2 && gShowHandles) {
            OfxPointD handles[8] = {
                { bb.x0, bb.y0 }, { (bb.x0 + bb.x1) * 0.5, bb.y0 }, { bb.x1, bb.y0 },
                { bb.x1, (bb.y0 + bb.y1) * 0.5 }, { bb.x1, bb.y1 }, { (bb.x0 + bb.x1) * 0.5, bb.y1 },
                { bb.x0, bb.y1 }, { bb.x0, (bb.y0 + bb.y1) * 0.5 }
            };
            const double hRadX = 10.0 * std::max(scale[0], 1e-9);
            const double hRayY = 10.0 * std::max(scale[1], 1e-9);
            for (int i = 0; i < 8; ++i) {
                OfxPointD handleDisp = shapeToDisplay(handles[i]);
                double dx = (rawPen.x - handleDisp.x) / hRadX;
                double dy = (rawPen.y - handleDisp.y) / hRayY;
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

        // ---- 3) Independent edge drag (diamond midpoint or anywhere near an edge) ----
        if (edgeMode && gPoints.size() >= 2) {
            double best = 1e300;
            int bestEdge = -1;
            const double tol = 12.0 * std::max(scale[0], scale[1]);
            const size_t n = dispPoints.size();
            const size_t nEdges = (n >= 3) ? n : 1;
            for (size_t i = 0; i < nEdges; ++i) {
                OfxPointD a = dispPoints[i];
                OfxPointD b = dispPoints[(i + 1) % n];
                double d2 = distSqToSegment(rawPen, a, b);
                if (d2 <= tol * tol && d2 < best) { best = d2; bestEdge = (int) i; }
            }
            if (bestEdge >= 0) {
                beginDrag(DM_Edge, pen, rawPen);
                gDragEdge = bestEdge;
                return kOfxStatOK;
            }
        }

        // ---- 4) Control points: grab to drag one point -------------------
        if (pointEditMode()) {
            double rX = 10.0 * std::max(scale[0], 1e-9);
            double rY = 10.0 * std::max(scale[1], 1e-9);
            for (size_t i = 0; i < dispPoints.size(); ++i) {
                double dx = (dispPoints[i].x - rawPen.x) / rX;
                double dy = (dispPoints[i].y - rawPen.y) / rY;
                if (dx * dx + dy * dy <= 1.0) {
                    beginDrag(DM_Point, pen, rawPen);
                    gDragIndex = (int) i;
                    return kOfxStatOK;   // a click on a point grabs it
                }
            }
        }

        // ---- 5) Center handle: drag = move (transform-controller style) --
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

        // ---- 6) Click inside the shape: move the whole shape -------------
        if (dispPoints.size() >= 3 && insidePolygon(dispPoints, rawPen.x, rawPen.y)) {
            beginDrag(DM_Move, pen, rawPen);
            return kOfxStatOK;
        }

        // ---- 7) Add-point mode: click on/near an edge to insert a point --
        if (gAddPointMode && !gCropMode && dispPoints.size() >= 2) {
            const double rad = 12.0 * std::max(scale[0], scale[1]);
            double best = rad * rad;
            size_t insertAt = dispPoints.size();
            bool foundEdge = false;
            const size_t n = dispPoints.size();
            const size_t nEdges = (n >= 3) ? n : 1;
            for (size_t i = 0; i < nEdges; ++i) {
                double d2 = distSqToSegment(rawPen, dispPoints[i], dispPoints[(i + 1) % n]);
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
                    beginDrag(DM_Point, pen, rawPen);
                    gDragIndex = (int) insertAt;   // grab the new point immediately
                    return kOfxStatOK;
                }
                logLine("add point: all slots used");
                return kOfxStatOK;
            }
        }

        // ---- 8) Add-point mode: Shift+click empty space to append ---------
        // A plain click on empty canvas is a selection/transform gesture, not
        // permission to change the polygon. Keep the old append capability as
        // an explicit modifier so existing Add Point users do not lose it.
        if (gAddPointMode && !gCropMode && shiftHeld()) {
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
            beginDrag(DM_Point, pen, rawPen);
            gDragIndex = (int) (newSlots.size() - 1);
            return kOfxStatOK;
        }
        return kOfxStatOK;
    }

    // ----------------------------------------------------------- PenMotion
    if (strcmp(action, kOfxInteractActionPenMotion) == 0) {
        cacheViewOrigin(inArgs);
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
        const ParamValues vals(paramSet, t);

        if (gDragMode == DM_Point || (gDragMode == DM_None && gDragIndex >= 0)) {
            // Dragging one control point (the original behaviour).
            if (gDragIndex < 0 || gDragIndex >= (int) gPoints.size() || gDragIndex >= (int) gSlots.size())
                return kOfxStatReplyDefault;
            OfxPointD pen = displayToShapeDragged(rawPen);
            gPoints[gDragIndex] = pen;
            writeSlotPoint((OfxImageEffectHandle) inst, inArgs, gSlots[gDragIndex], pen);
            return kOfxStatOK;
        }

        if (gDragMode == DM_Edge) {
            const size_t n = gDragStartPoints.size();
            if (n < 2 || gDragEdge < 0 || gDragEdge >= (int) n ||
                gDragEdge >= (int) gSlots.size())
                return kOfxStatReplyDefault;
            OfxPointD pen = displayToShapeDragged(rawPen);
            std::vector<OfxPointD> cropped;
            if (!cropEdgeFromDrag(gDragStartPoints, (size_t) gDragEdge,
                                  gDragStartShape, pen, cropped))
                return kOfxStatReplyDefault;
            const size_t next = ((size_t) gDragEdge + 1) % n;
            if (next >= gSlots.size())
                return kOfxStatReplyDefault;
            const OfxPointD pa = cropped[gDragEdge];
            const OfxPointD pb = cropped[next];
            gParamHost->paramEditBegin(paramSet, "Crop edge");
            vals.writePointRaw(gSlots[gDragEdge], pa, gFrameExt[0], gFrameExt[1]);
            vals.writePointRaw(gSlots[next], pb, gFrameExt[0], gFrameExt[1]);
            setShapeKindCustomAtTime(paramSet, t);
            gParamHost->paramEditEnd(paramSet);
            // Keep the current overlay coherent even before the host's next
            // Draw; subsequent motions still use the original drag snapshot.
            gPoints[gDragEdge] = pa;
            gPoints[next] = pb;
            return kOfxStatOK;
        }

        if (gDragMode == DM_Move) {
            if (gFrameExt[0] <= 0.0 || gFrameExt[1] <= 0.0)
                return kOfxStatReplyDefault;
            const double dx = rawPen.x - gDragStartRaw.x;
            const double dy = rawPen.y - gDragStartRaw.y;
            double dxPct = (dx / gFrameExt[0]) * 100.0;
            double dyPct = (dy / gFrameExt[1]) * 100.0;
            if (shiftHeld()) {   // Shift: lock to the dominant screen axis
                if (std::fabs(dx) >= std::fabs(dy)) dyPct = 0.0; else dxPct = 0.0;
            }
            gParamHost->paramEditBegin(paramSet, "Move shape");
            vals.setDouble(pname::kOffsetX, gDragOffXPct0 + dxPct);
            vals.setDouble(pname::kOffsetY, gDragOffYPct0 + dyPct);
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
            double newRot = gDragRotDeg0 + ddeg;
            if (shiftHeld()) {
                // Shift snaps rotation to 15-degree increments, as in Figma.
                newRot = std::round(newRot / 15.0) * 15.0;
            }
            newRot = std::max(-3600.0, std::min(3600.0, newRot));

            RotationAnchor anchor;
            anchor.centerX = gDragCenX0;
            anchor.centerY = gDragCenY0;
            anchor.oldOffsetX = gDragOffX0;
            anchor.oldOffsetY = gDragOffY0;
            anchor.pivotX = gDragCenterDisp.x;
            anchor.pivotY = gDragCenterDisp.y;
            const double delta = (newRot - gDragRotDeg0) * 3.14159265358979323846 / 180.0;
            anchor.deltaCos = std::cos(delta);
            anchor.deltaSin = std::sin(delta);
            anchor.frameWidth = gFrameExt[0];
            anchor.frameHeight = gFrameExt[1];
            anchor.oldOffsetXPct = gDragOffXPct0;
            anchor.oldOffsetYPct = gDragOffYPct0;
            const OffsetPercent rotated = compensatedRotationOffset(anchor);
            const double newOffXPct = std::max(-1000.0, std::min(1000.0, rotated.x));
            const double newOffYPct = std::max(-1000.0, std::min(1000.0, rotated.y));

            gParamHost->paramEditBegin(paramSet, "Rotate shape");
            vals.setDouble(pname::kShapeRotation, newRot);
            vals.setDouble(pname::kOffsetX, newOffXPct);
            vals.setDouble(pname::kOffsetY, newOffYPct);
            gParamHost->paramEditEnd(paramSet);
            return kOfxStatOK;
        }

        if (gDragMode == DM_Resize) {
            const size_t n = gDragStartPoints.size();
            if (n < 2 || gFrameExt[0] <= 0.0 || gFrameExt[1] <= 0.0)
                return kOfxStatReplyDefault;
            OfxPointD pen = displayToShapeDragged(rawPen);
            BBox bb0 = bboxOf(gDragStartPoints);
            if (!bb0.valid || bb0.x1 - bb0.x0 <= 1e-9 || bb0.y1 - bb0.y0 <= 1e-9)
                return kOfxStatReplyDefault;

            double fx = 1.0, fy = 1.0;
            const double o0 = gDragOppPt.x, h0 = gDragHandlePt.x;
            const double o0y = gDragOppPt.y, h0y = gDragHandlePt.y;
            if (gDragMoveX && std::fabs(h0 - o0) > 1e-9) {
                fx = (pen.x - o0) / (h0 - o0);
                if (fx < 0.02) fx = 0.02;
            }
            const bool isCorner = gDragMoveX && gDragMoveY;
            if (gDragMoveY && std::fabs(h0y - o0y) > 1e-9) {
                fy = (pen.y - o0y) / (h0y - o0y);
                if (fy < 0.02) fy = 0.02;
            }
            if (isCorner && (shiftHeld() || ctrlHeld() || gLockProp)) {
                const double f = std::fabs(fx) >= std::fabs(fy) ? fx : fy;
                fx = fy = f;
            }

            // Carry the resize in the same Width/Height parameters as the
            // Inspector. Compensate Offset X/Y so the opposite handle remains
            // fixed even when the shape is rotated. Points and preset identity
            // are not destroyed by an ordinary transform resize.
            const double oldW = std::max(1.0, gDragWidthPct0);
            const double oldH = std::max(1.0, gDragHeightPct0);
            const double newW = gDragMoveX
                ? std::max(1.0, std::min(1000.0, oldW * fx)) : oldW;
            const double newH = gDragMoveY
                ? std::max(1.0, std::min(1000.0, oldH * fy)) : oldH;
            const double actualFx = newW / oldW;
            const double actualFy = newH / oldH;
            const double newScaleX = gDragScaleX0 * actualFx;
            const double newScaleY = gDragScaleY0 * actualFy;

            ResizeAnchor anchor;
            anchor.oldScaleX = gDragScaleX0;
            anchor.oldScaleY = gDragScaleY0;
            anchor.newScaleX = newScaleX;
            anchor.newScaleY = newScaleY;
            anchor.oppositeX = gDragOppPt.x;
            anchor.oppositeY = gDragOppPt.y;
            anchor.centerX = gDragCenX0;
            anchor.centerY = gDragCenY0;
            anchor.rotationCos = gDragRotCos0;
            anchor.rotationSin = gDragRotSin0;
            anchor.frameWidth = gFrameExt[0];
            anchor.frameHeight = gFrameExt[1];
            anchor.oldOffsetXPct = gDragOffXPct0;
            anchor.oldOffsetYPct = gDragOffYPct0;
            const OffsetPercent compensated = compensatedResizeOffset(anchor);
            const double newOffXPct = std::max(-1000.0, std::min(1000.0, compensated.x));
            const double newOffYPct = std::max(-1000.0, std::min(1000.0, compensated.y));

            gParamHost->paramEditBegin(paramSet, "Resize shape");
            if (gDragMoveX) vals.setDouble(pname::kShapeWidth, newW);
            if (gDragMoveY) vals.setDouble(pname::kShapeHeight, newH);
            vals.setDouble(pname::kOffsetX, newOffXPct);
            vals.setDouble(pname::kOffsetY, newOffYPct);
            gParamHost->paramEditEnd(paramSet);
            return kOfxStatOK;
        }

        return kOfxStatReplyDefault;
    }

    // --------------------------------------------------------------- PenUp
    if (strcmp(action, kOfxInteractActionPenUp) == 0) {
        const bool wasDragging = gDragMode != DM_None || gDragIndex >= 0;
        // Always clear the local gesture, even if the host delivered PenUp
        // after a focus change. A stale drag would otherwise hide the UI on
        // the next Draw indefinitely.
        endDrag();
        return wasDragging ? kOfxStatOK : kOfxStatReplyDefault;
    }
    return kOfxStatReplyDefault;
}
