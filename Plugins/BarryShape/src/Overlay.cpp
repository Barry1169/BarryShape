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
#include "ViewerToolbar.h"
#include "Rounding.h"
#include "Morph.h"
#if !defined(_WIN32)
#define VK_CONTROL 0
#define VK_SHIFT 0
#define VK_MENU 0
#endif
#include <cstdio>
#include <cstdarg>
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
    bool   gControllerLabels = true;                   // show full toolbar names
    double gControllerSize = 100.0;                    // button bar size, percent
    int    gControllerPos = 0;                         // 0 viewer, 1 below shape, 2 above shape
    double gControllerOpacity = 90.0;                  // button bar opacity, percent
    double gBtnUnitX = 1.0, gBtnUnitY = 1.0;           // canonical units per toolbar pixel
    barry_toolbar::Layout gToolbarLayout;              // last shared drawing/hit-test layout
    bool   gToolbarLayoutValid = false;                // a Draw or PenDown built a finite layout
    ViewerAnchor gViewerAnchor;                        // actual Windows cursor/viewer calibration
    barry_toolbar::Layout gToolbarScreenLayout;        // top-left window-space hit rectangles
    bool   gToolbarScreenLayoutValid = false;          // screen layout belongs to the last Draw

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
#define gToolbarLayout (gState.gToolbarLayout)
#define gToolbarLayoutValid (gState.gToolbarLayoutValid)
#define gViewerAnchor (gState.gViewerAnchor)
#define gToolbarScreenLayout (gState.gToolbarScreenLayout)
#define gToolbarScreenLayoutValid (gState.gToolbarScreenLayoutValid)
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

// UI diagnostics use the same host log as the rest of the plugin. Keep the
// messages prefixed with "ui:" so they are easy to find in BarryShape.log.
static void uiLog(const char *format, ...)
{
    char line[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    line[sizeof(line) - 1] = '\0';
    logLine(line);
}

struct ViewerCursor {
    int x = 0, y = 0;
    int width = 0, height = 0;
};

// Resolve's PenViewportPosition is not a reliable source for this mapping.
// On Windows, ask the window under the cursor for its actual client-space
// position instead of trusting the host's viewport property. Stability checks
// reject samples that do not describe a stationary viewer.
static bool readViewerCursor(ViewerCursor &cursor)
{
#if defined(_WIN32)
    POINT screen = { 0, 0 };
    if (!GetCursorPos(&screen))
        return false;
    HWND window = WindowFromPoint(screen);
    if (!window)
        window = GetForegroundWindow();
    if (!window)
        return false;

    POINT client = screen;
    RECT clientRect = { 0, 0, 0, 0 };
    if (!ScreenToClient(window, &client) || !GetClientRect(window, &clientRect))
        return false;
    cursor.x = client.x;
    cursor.y = client.y;
    cursor.width = clientRect.right - clientRect.left;
    cursor.height = clientRect.bottom - clientRect.top;
    return cursor.width > 0 && cursor.height > 0 &&
           cursor.x >= 0 && cursor.y >= 0 &&
           cursor.x < cursor.width && cursor.y < cursor.height;
#else
    (void) cursor;
    return false;
#endif
}

static bool scaleDifferent(double oldScale, double newScale)
{
    if (!std::isfinite(oldScale) || !std::isfinite(newScale) ||
        oldScale <= 0.0 || newScale <= 0.0)
        return true;
    return std::fabs(newScale - oldScale) >
           1e-6 * std::max(1.0, std::max(oldScale, newScale));
}

// Read a real cursor sample and, when appropriate, replace the cached viewer
// anchor. Hover samples are only accepted as a stability check; PenDown and a
// changed zoom/viewport are allowed to establish a new anchor.
static bool updateViewerAnchor(OfxPropertySetHandle inArgs, bool allowUpdate,
                               ViewerCursor *cursorOut = nullptr)
{
    double pen[2] = { 0.0, 0.0 };
    double scale[2] = { 1.0, 1.0 };
    if (gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 0, &pen[0]) != kOfxStatOK ||
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 1, &pen[1]) != kOfxStatOK ||
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &scale[0]) != kOfxStatOK ||
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &scale[1]) != kOfxStatOK)
        return false;

    ViewerCursor cursor;
    if (!readViewerCursor(cursor))
        return false;
    if (cursorOut)
        *cursorOut = cursor;

    ViewerAnchor candidate;
    if (!viewerAnchorFromCursor(pen[0], pen[1], cursor.x, cursor.y,
                                cursor.width, cursor.height, scale[0], scale[1], candidate))
        return false;

    if (!gViewerAnchor.valid || allowUpdate) {
        const bool hadAnchor = gViewerAnchor.valid;
        gViewerAnchor = candidate;
        if (!hadAnchor || allowUpdate)
            uiLog("ui: viewer anchor update pen=(%.3f,%.3f) cursor=(%d,%d) viewport=(%d,%d) scale=(%.6f,%.6f) origin=(%.3f,%.3f)",
                  pen[0], pen[1], cursor.x, cursor.y, cursor.width, cursor.height,
                  scale[0], scale[1], candidate.originX, candidate.originY);
        return true;
    }

    const bool viewChanged =
        cursor.width != gViewerAnchor.viewportWidth ||
        cursor.height != gViewerAnchor.viewportHeight ||
        scaleDifferent(gViewerAnchor.reportedScaleX, scale[0]) ||
        scaleDifferent(gViewerAnchor.reportedScaleY, scale[1]);
    if (viewChanged) {
        gViewerAnchor = candidate;
        uiLog("ui: viewer anchor view update cursor=(%d,%d) viewport=(%d,%d) scale=(%.6f,%.6f) origin=(%.3f,%.3f)",
              cursor.x, cursor.y, cursor.width, cursor.height, scale[0], scale[1],
              candidate.originX, candidate.originY);
        return true;
    }

    // With a stationary viewer, moving the pointer must not move the computed
    // origin. Reject an inconsistent sample rather than making the toolbar
    // follow the mouse. A small tolerance covers integer cursor rounding.
    const double toleranceX = 2.0 * scale[0];
    const double toleranceY = 2.0 * scale[1];
    if (std::fabs(candidate.originX - gViewerAnchor.originX) <= toleranceX &&
        std::fabs(candidate.originY - gViewerAnchor.originY) <= toleranceY)
        return true;

    static unsigned long rejectedSamples = 0;
    if (rejectedSamples++ % 20 == 0)
        uiLog("ui: viewer anchor rejected pen=(%.3f,%.3f) cursor=(%d,%d) candidate=(%.3f,%.3f) cached=(%.3f,%.3f)",
              pen[0], pen[1], cursor.x, cursor.y, candidate.originX, candidate.originY,
              gViewerAnchor.originX, gViewerAnchor.originY);
    return false;
}

// PixelScale can change on a wheel zoom without a pen event. Until the next
// real cursor sample, preserve the last reference point under that zoom.
static void refreshViewerAnchorForDraw(double scaleX, double scaleY)
{
    if (!gViewerAnchor.valid)
        return;

    ViewerCursor cursor;
    if (readViewerCursor(cursor) &&
        (cursor.width != gViewerAnchor.viewportWidth ||
         cursor.height != gViewerAnchor.viewportHeight)) {
        gViewerAnchor.valid = false;
        gToolbarScreenLayoutValid = false;
        uiLog("ui: viewer anchor invalidated by viewport resize");
        return;
    }

    if (!scaleDifferent(gViewerAnchor.reportedScaleX, scaleX) &&
        !scaleDifferent(gViewerAnchor.reportedScaleY, scaleY))
        return;

    ViewerAnchor updated;
    if (viewerAnchorAtScale(gViewerAnchor, scaleX, scaleY, updated)) {
        gViewerAnchor = updated;
        uiLog("ui: viewer anchor zoom update scale=(%.6f,%.6f) origin=(%.3f,%.3f)",
              scaleX, scaleY, updated.originX, updated.originY);
    } else {
        gViewerAnchor.valid = false;
        gToolbarScreenLayoutValid = false;
        uiLog("ui: viewer anchor invalidated by zoom");
    }
}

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
    uiLog("ui: clear instance=%p selected=%p", inst, gSelectedInstance);
    gOverlayStates.erase(inst);
    clearVisibility(inst);
    if (gSelectedInstance == inst) {
        gSelectedInstance = nullptr;
        uiLog("ui: selection cleared instance=%p", inst);
    }
}

static void selectOverlayInstance(const void *inst)
{
    if (!inst || gSelectedInstance == inst) return;
    const void *previous = gSelectedInstance;
    if (gSelectedInstance) {
        auto old = gOverlayStates.find(gSelectedInstance);
        if (old != gOverlayStates.end()) cancelDrag(old->second);
    }
    gSelectedInstance = inst;
    uiLog("ui: select instance=%p previous=%p", inst, previous);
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
    uiLog("ui: drag begin mode=%d raw=(%.3f,%.3f)", mode, rawPen.x, rawPen.y);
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
    if (gDragMode != DM_None || gDragIndex >= 0)
        uiLog("ui: drag end mode=%d index=%d", gDragMode, gDragIndex);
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

// Toolbar rectangles use canonical display coordinates. Drawing and hit-testing
// consume the same shared five-control layout.
using OverlayRect = barry_toolbar::Rect;
constexpr int kToolbarButtonCount = barry_toolbar::kButtonCount;

// The control box is one row of five 96x36-pixel cells. Its default origin is
// the viewer's bottom-left corner, calibrated from the actual Windows cursor
// and canonical pen position. Resolve's PenViewportPosition is deliberately
// not used. The legacy below/above-shape positions are retained for existing
// projects. pts are DISPLAY-space points.
static bool overlayButtonRects(const std::vector<OfxPointD> &dispPts,
                               double psx, double psy,
                               OverlayRect out[kToolbarButtonCount], OverlayRect *panelOut)
{
    gToolbarLayoutValid = false;
    if (!std::isfinite(psx) || psx <= 0.0) {
        psx = 1.0;
        uiLog("ui: toolbar x scale fallback=%.6f", psx);
    }
    if (!std::isfinite(psy) || psy <= 0.0) {
        psy = 1.0;
        uiLog("ui: toolbar y scale fallback=%.6f", psy);
    }
    const bool viewerAnchored = gControllerPos == 0 && gViewerAnchor.valid;
    // PixelScale comes from the current Draw. Do not reuse the cached anchor
    // scale here: it can be stale after a zoom and makes the controls grow or
    // shrink with the viewer instead of staying screen-sized.

    const BBox b = bboxOf(dispPts);
    if (gControllerPos != 0 && !b.valid)
        return false;

    const double size = std::max(50.0, std::min(200.0, gControllerSize)) / 100.0;
    const double unitX = psx * size;
    const double unitY = psy * size;
    const double strideW = (gControllerLabels ? barry_toolbar::kCellWidth
                                               : barry_toolbar::kCompactCellWidth) * unitX;
    const double strideH = barry_toolbar::kCellHeight * unitY;
    const double panelW = barry_toolbar::kColumns * strideW;
    const double panelH = barry_toolbar::kRows * strideH;
    const double marginX = barry_toolbar::kMargin * psx;
    const double marginY = barry_toolbar::kMargin * psy;

    double x = marginX;
    double y = marginY;
    if (gControllerPos == 1) {          // below the shape, left-aligned
        x = b.x0;
        y = b.y0 - marginY - panelH;
    } else if (gControllerPos == 2) {   // above the shape, left-aligned
        x = b.x0;
        y = b.y1 + marginY;
    } else if (viewerAnchored) {
        x = gViewerAnchor.originX + marginX;
        y = gViewerAnchor.originY + marginY;
    }
    // Until the first real viewer sample arrives, keep the last safe layout
    // only as a temporary fallback. This is not the persistent image-anchor
    // default; diagnostics make the calibration state visible in the log.
    if (gControllerPos == 0 && !viewerAnchored) {
        static unsigned long fallbackLogs = 0;
        if (fallbackLogs++ % 30 == 0)
            uiLog("ui: viewer toolbar fallback anchor unavailable; using canonical origin");
    }

    if (gControllerPos != 0) {
        // Shape-relative anchors stay inside the frame when it is known.
        if (gFrameExt[0] > 0.0) {
            const double maxX = gFrameExt[0] - marginX - panelW;
            x = maxX >= marginX ? std::max(marginX, std::min(x, maxX)) : marginX;
        } else if (x < marginX) {
            x = marginX;
        }
        if (gFrameExt[1] > 0.0) {
            const double maxY = gFrameExt[1] - marginY - panelH;
            y = maxY >= marginY ? std::max(marginY, std::min(y, maxY)) : marginY;
        } else if (y < marginY) {
            y = marginY;
        }
    }

    barry_toolbar::Layout layout;
    if (!barry_toolbar::makeLayout(x, y, psx, psy, gControllerSize,
                                   gControllerLabels, layout)) {
        uiLog("ui: toolbar layout failed panel=(%.3f,%.3f) scale=(%.6f,%.6f) size=%.1f",
              x, y, psx, psy, gControllerSize);
        return false;
    }
    gToolbarLayout = layout;
    gToolbarLayoutValid = true;
    gBtnUnitX = layout.unitX;
    gBtnUnitY = layout.unitY;
    for (int i = 0; i < kToolbarButtonCount; ++i)
        out[i] = layout.buttons[i];
    if (panelOut)
        *panelOut = layout.panel;
    return true;
}

// Cache the exact drawn rectangles in the viewer window's top-left coordinate
// system. PenDown can then hit-test the real cursor without converting through
// Resolve's unreliable PenViewportPosition property.
static void cacheToolbarScreenLayout()
{
    gToolbarScreenLayoutValid = false;
    if (!gToolbarLayoutValid || gControllerPos != 0 || !gViewerAnchor.valid)
        return;

    barry_toolbar::Layout screen;
    if (!barry_toolbar::makeViewerScreenLayout(
            gToolbarLayout, gViewerAnchor.originX, gViewerAnchor.originY,
            gViewerAnchor.viewportHeight, screen))
        return;
    gToolbarScreenLayout = screen;
    gToolbarScreenLayoutValid = true;
}

// Built-in 5x7 bitmap lettering used as a fallback when the host does not
// provide the DrawSuite text renderer.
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

// Draw `label` centred in button rect r. Prefer the host's native text
// renderer; the bitmap font is only a compatibility fallback for hosts that
// do not implement drawText.
static void drawButtonText(OfxDrawContextHandle ctx, const char *label, const OverlayRect &r)
{
    const int len = (int) std::strlen(label);
    if (len <= 0)
        return;

    if (gDrawHost->drawText) {
        OfxPointD center = { (r.x0 + r.x1) * 0.5, (r.y0 + r.y1) * 0.5 };
        const OfxStatus textStatus = gDrawHost->drawText(
            ctx, label, &center,
            kOfxDrawTextAlignmentCenterH | kOfxDrawTextAlignmentCenterV);
        if (textStatus == kOfxStatOK)
            return;
    }

    const double unitX = gBtnUnitX, unitY = gBtnUnitY;
    if (!std::isfinite(unitX) || !std::isfinite(unitY) || unitX <= 0.0 || unitY <= 0.0)
        return;
    const double faceWpx = (r.x1 - r.x0) / unitX;
    const double faceHpx = (r.y1 - r.y0) / unitY;
    if (!std::isfinite(faceWpx) || !std::isfinite(faceHpx) || faceWpx <= 0.0 || faceHpx <= 0.0)
        return;

    const double availW = faceWpx - 6.0;
    if (availW < 1.0)
        return;
    double scale = barry_toolbar::kBitmapTextScale;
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

// Draw the five real viewer controls. Toggle state is shown by a yellow
// border and green text; inactive buttons are white.
static void drawOverlayButtons(OfxDrawContextHandle ctx,
                               const OverlayRect r[kToolbarButtonCount],
                               const OverlayRect *panel)
{
    (void) panel; // no enclosing panel is drawn
    const bool on[kToolbarButtonCount] = {
        gResizeMode, gCropMode, gAddPointMode, gEdgeEditMode, gShowHandles
    };
    const float op = (float) std::max(0.2, std::min(1.0, gControllerOpacity / 100.0));
    OfxRGBAColourF white  = { 1.00f, 1.00f, 1.00f, op };
    OfxRGBAColourF green  = { 0.35f, 1.00f, 0.45f, op };
    OfxRGBAColourF yellow = { 1.00f, 0.80f, 0.10f, op };
    OfxRGBAColourF border = { 0.65f, 0.70f, 0.75f, op };
    OfxRGBAColourF face   = { 0.045f, 0.055f, 0.07f, op };

    for (int i = 0; i < kToolbarButtonCount; ++i) {
        const bool isOn = on[i];
        OfxPointD corners[2] = { { r[i].x0, r[i].y0 }, { r[i].x1, r[i].y1 } };
        gDrawHost->setColour(ctx, &face);
        gDrawHost->draw(ctx, kOfxDrawPrimitiveRectangle, corners, 2);

        OfxPointD edge[4] = { { r[i].x0, r[i].y0 }, { r[i].x1, r[i].y0 },
                              { r[i].x1, r[i].y1 }, { r[i].x0, r[i].y1 } };
        gDrawHost->setColour(ctx, isOn ? &yellow : &border);
        gDrawHost->setLineWidth(ctx, 1.0f);
        gDrawHost->draw(ctx, kOfxDrawPrimitiveLineLoop, edge, 4);

        const char *text = gControllerLabels ? barry_toolbar::label(i)
                                             : barry_toolbar::shortLabel(i);
        gDrawHost->setColour(ctx, isOn ? &green : &white);
        drawButtonText(ctx, text, r[i]);
    }
    static unsigned long uiToolbarDrawSequence = 0;
    if (panel && (uiToolbarDrawSequence++ % 30 == 0))
        uiLog("ui: toolbar drawn panel=(%.2f,%.2f)-(%.2f,%.2f) buttons=%d",
              panel->x0, panel->y0, panel->x1, panel->y1, kToolbarButtonCount);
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
        if (vals.readInt(pname::kControllerPos, iv)) {
            const int previousPos = gControllerPos;
            gControllerPos = std::max(0, std::min(2, iv));
            if (previousPos != gControllerPos) {
                gToolbarLayoutValid = false;
                gToolbarScreenLayoutValid = false;
            }
        }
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
        uiLog("ui: lifecycle action=%s", action);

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
    if (!gPropHost || !gEffectHost || !gParamHost) {
        uiLog("ui: action=%s rejected missing host suites", action);
        return kOfxStatReplyDefault;
    }

    const void *inst = overlayInstance(inArgs, handle);
    if (!inst) {
        logLine("overlay: could not resolve the effect instance");
        uiLog("ui: action=%s could not resolve effect instance", action);
        return kOfxStatReplyDefault;
    }
    OverlayStateGuard stateGuard(inst);
    if (strcmp(action, kOfxInteractActionDraw) != 0 &&
        strcmp(action, kOfxInteractActionPenMotion) != 0)
        uiLog("ui: action=%s instance=%p selected=%p", action, inst, gSelectedInstance);

    // Resolve's focus follows the node under the pointer. Keep the overlay
    // selection in step even when another effect owns the pen events.
    if (strcmp(action, kOfxInteractActionGainFocus) == 0) {
        if (!inst) return kOfxStatReplyDefault;
        uiLog("ui: gain focus instance=%p", inst);
        selectOverlayInstance(inst);
        return kOfxStatOK;
    }
    if (strcmp(action, kOfxInteractActionLoseFocus) == 0) {
        // Resolve can move focus to the Inspector or another panel during a
        // canvas click. That must not deselect the shape or make its overlay
        // disappear. A different instance that gains focus will select itself.
        uiLog("ui: lose focus instance=%p selected=%p", inst, gSelectedInstance);
        if (gSelectedInstance == inst)
            cancelDrag(gState);
        return kOfxStatOK;
    }

    // ---------------------------------------------------------------- Draw
    if (strcmp(action, kOfxInteractActionDraw) == 0 && !gDrawHost)
        uiLog("ui: draw unavailable drawSuite=null instance=%p", inst);
    if (strcmp(action, kOfxInteractActionDraw) == 0 && gDrawHost) {
        // The draw context is passed to us as a property of the Draw action.
        void *ctxPtr = nullptr;
        gPropHost->propGetPointer(inArgs, kOfxInteractPropDrawContext, 0, &ctxPtr);
        OfxDrawContextHandle ctx = (OfxDrawContextHandle) ctxPtr;
        if (!gSelectedInstance ||
            gOverlayStates.find(gSelectedInstance) == gOverlayStates.end())
            gSelectedInstance = inst;
        const bool canvasSelected = gSelectedInstance == inst;
        // A Draw either rebuilds both layouts or leaves no stale hit target.
        gToolbarLayoutValid = false;
        gToolbarScreenLayoutValid = false;

        double drawScale[2] = { 1.0, 1.0 };
        if (gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &drawScale[0]) == kOfxStatOK &&
            gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &drawScale[1]) == kOfxStatOK)
            refreshViewerAnchorForDraw(drawScale[0], drawScale[1]);

        if (!loadPolygonParam(inArgs, inst)) {
            logLine("draw: could not load effect parameters");
            uiLog("ui: draw parameter load failed instance=%p", inst);
            return kOfxStatReplyDefault;
        }
        static unsigned long uiDrawSequence = 0;
        if (!canvasSelected || (uiDrawSequence++ % 30 == 0))
            uiLog("ui: draw instance=%p selected=%p canvas=%d ctx=%p points=%zu track=%d layoutValid=%d toolbar=%s",
                  inst, gSelectedInstance, canvasSelected, ctx, gPoints.size(), gTrackActive, gToolbarLayoutValid,
                  canvasSelected ? "requested" : "suppressed-selection");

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
            // The blended outline is view-only, but the real viewer controls
            // remain available while the outline is empty or animating.
            if (canvasSelected) {
                double ps[2] = { 1.0, 1.0 };
                gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &ps[0]);
                gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &ps[1]);
                OverlayRect rects[kToolbarButtonCount], panel;
                if (overlayButtonRects(mo, ps[0], ps[1], rects, &panel)) {
                    cacheToolbarScreenLayout();
                    drawOverlayButtons(ctx, rects, &panel);
                }
            }
            return kOfxStatOK;
        }

        // Draw the shape where the render puts it. The guard moves the points now and
        // moves them back automatically when Draw ends, at any return.
        struct ShiftGuard {
            std::vector<OfxPointD> savedPoints;
            ShiftGuard() : savedPoints(gPoints)
            {
                for (OfxPointD &p : gPoints)
                    p = shapeToDisplay(p);
            }
            ~ShiftGuard() { gPoints = savedPoints; }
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
            OverlayRect rects[kToolbarButtonCount], panel;
            if (overlayButtonRects(gPoints, pscale[0], pscale[1], rects, &panel)) {
                cacheToolbarScreenLayout();
                drawOverlayButtons(ctx, rects, &panel);
            }
        }

        return kOfxStatOK;
    }

    // ------------------------------------------------------------- PenDown
    if (strcmp(action, kOfxInteractActionPenDown) == 0) {
        if (!loadPolygonParam(inArgs, inst)) {
            uiLog("ui: penDown parameter load failed instance=%p", inst);
            return kOfxStatReplyDefault;
        }

        // The clicked instance owns this gesture immediately. In particular,
        // do not swallow the first drag while Resolve is changing focus: that
        // makes the shape feel as though it vanished or ignores the click.
        if (inst) selectOverlayInstance(inst);

        ViewerCursor cursor;
        const bool cursorValid = updateViewerAnchor(inArgs, true, &cursor);

        double penArr[2] = { 0.0, 0.0 };
        double scale[2] = { 1.0, 1.0 };
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 0, &penArr[0]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 1, &penArr[1]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &scale[0]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &scale[1]);
        int hostViewport[2] = { -1, -1 };
        gPropHost->propGetInt(inArgs, kOfxInteractPropPenViewportPosition, 0, &hostViewport[0]);
        gPropHost->propGetInt(inArgs, kOfxInteractPropPenViewportPosition, 1, &hostViewport[1]);
        OfxPointD rawPen{ penArr[0], penArr[1] };
        OfxPointD pen = displayToShape(rawPen);   // shape space
        // Hit-test in display space, exactly where the handles are drawn.
        // Canonical-space hit tests become wrong after rotation/non-uniform scale.
        std::vector<OfxPointD> dispPoints = gPoints;
        for (OfxPointD &p : dispPoints)
            p = shapeToDisplay(p);

        uiLog("ui: penDown instance=%p pen=(%.3f,%.3f) cursor=(%d,%d) viewport=(%d,%d) hostViewport=(%d,%d) cursorValid=%d scale=(%.6f,%.6f) points=%zu track=%d",
              inst, rawPen.x, rawPen.y, cursor.x, cursor.y, cursor.width, cursor.height,
              hostViewport[0], hostViewport[1], cursorValid ? 1 : 0,
              scale[0], scale[1], gPoints.size(), gTrackActive);
        gDragIndex = -1;
        endDrag();

        // ---- 0) On-screen control box ------------------------------------
        // The same rectangles are used by Draw and PenDown. The five buttons
        // toggle their Inspector parameters. Clicking a button starts no drag.
        {
            const std::vector<OfxPointD> toolbarPoints = gTrackActive
                ? trackOutlineDisplay() : dispPoints;
            OverlayRect rects[kToolbarButtonCount] = {};
            OverlayRect panel = {};
            // Use the layout from the last Draw whenever one exists. A pen
            // event can arrive before the next redraw after a zoom or edit;
            // recomputing here would hit-test a different toolbar than the
            // one the user actually clicked. If viewer anchoring just became
            // available, however, the old fallback is not the layout to use.
            if (gControllerPos == 0 && !gToolbarScreenLayoutValid)
                gToolbarLayoutValid = false;
            bool haveLayout = gToolbarLayoutValid;
            if (haveLayout) {
                panel = gToolbarLayout.panel;
                for (int i = 0; i < kToolbarButtonCount; ++i)
                    rects[i] = gToolbarLayout.buttons[i];
            } else {
                haveLayout = overlayButtonRects(toolbarPoints, scale[0], scale[1],
                                                rects, &panel);
                if (haveLayout)
                    cacheToolbarScreenLayout();
            }

            // Viewer mode has an exact window-space copy of the drawn
            // rectangles. Use the real cursor for that hit test; all other
            // modes retain the canonical display-space hit test.
            const bool screenHit = gControllerPos == 0 && cursorValid &&
                                   gToolbarScreenLayoutValid;
            const int button = screenHit
                ? barry_toolbar::buttonAt(gToolbarScreenLayout, cursor.x, cursor.y)
                : haveLayout
                    ? barry_toolbar::buttonAt(gToolbarLayout, rawPen.x, rawPen.y) : -1;
            const OverlayRect &hitPanel = screenHit ? gToolbarScreenLayout.panel : panel;
            uiLog("ui: toolbar hit test layout=%d screen=%d button=%d pen=(%.3f,%.3f) cursor=(%d,%d) panel=(%.2f,%.2f)-(%.2f,%.2f)",
                  haveLayout, screenHit ? 1 : 0, button, rawPen.x, rawPen.y,
                  cursor.x, cursor.y, hitPanel.x0, hitPanel.y0, hitPanel.x1, hitPanel.y1);
            if (button >= 0) {
                void *buttonInst = nullptr;
                gPropHost->propGetPointer(inArgs, kOfxPropEffectInstance, 0, &buttonInst);
                if (!buttonInst)
                    buttonInst = const_cast<void *>(inst);
                if (buttonInst) {
                    OfxParamSetHandle buttonParams = nullptr;
                    gEffectHost->getParamSet((OfxImageEffectHandle) buttonInst, &buttonParams);
                    double buttonTime = 0.0;
                    gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &buttonTime);
                    if (buttonParams) {
                        const ParamValues values(buttonParams, buttonTime);
                        gParamHost->paramEditBegin(buttonParams, "Viewer button");
                        const barry_toolbar::ToolbarAction buttonAction =
                            barry_toolbar::actionForButton(button);
                        const char *parameterName = nullptr;
                        bool *localValue = nullptr;
                        switch (buttonAction) {
                        case barry_toolbar::ActionResize:
                            parameterName = pname::kResizeMode; localValue = &gResizeMode; break;
                        case barry_toolbar::ActionCrop:
                            parameterName = pname::kCropMode; localValue = &gCropMode; break;
                        case barry_toolbar::ActionAddPoint:
                            parameterName = pname::kAddPointMode; localValue = &gAddPointMode; break;
                        case barry_toolbar::ActionEdge:
                            parameterName = pname::kEdgeEditMode; localValue = &gEdgeEditMode; break;
                        case barry_toolbar::ActionGuides:
                            parameterName = pname::kShowHandles; localValue = &gShowHandles; break;
                        default:
                            break;
                        }
                        if (parameterName && localValue) {
                            const bool next = !*localValue;
                            values.setBool(parameterName, next);
                            // Keep the local view coherent before the next Draw.
                            *localValue = next;
                            logLine("viewer button: toggle updated");
                        }
                        gParamHost->paramEditEnd(buttonParams);
                    }
                }
                return kOfxStatOK;
            }
        }

        if (gPoints.empty() && !gTrackActive) {
            uiLog("ui: penDown empty shape return points=%zu track=%d", gPoints.size(), gTrackActive);
            return kOfxStatOK;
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
        // Hover samples can initialize or validate the viewer anchor even
        // when there is no active shape drag to trap.
        updateViewerAnchor(inArgs, false);
        static unsigned long uiMotionSequence = 0;
        if (uiMotionSequence++ % 20 == 0)
            uiLog("ui: penMotion drag=%d index=%d", gDragMode, gDragIndex);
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
        uiLog("ui: penUp drag=%d index=%d", gDragMode, gDragIndex);
        const bool wasDragging = gDragMode != DM_None || gDragIndex >= 0;
        // Always clear the local gesture, even if the host delivered PenUp
        // after a focus change. A stale drag would otherwise hide the UI on
        // the next Draw indefinitely.
        endDrag();
        uiLog("ui: penUp complete wasDragging=%d", wasDragging);
        return wasDragging ? kOfxStatOK : kOfxStatReplyDefault;
    }
    return kOfxStatReplyDefault;
}
