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
#include "ofxKeySyms.h"
#include "ParamDefs.h"
#include "ParamValues.h"
#include "ShapeData.h"
#include "Inspector.h"
#include "Geometry.h"
#include "OverlayMath.h"
#include "ViewerToolbar.h"
#if !defined(_WIN32)
#define VK_CONTROL 0
#define VK_SHIFT 0
#define VK_MENU 0
#include <dlfcn.h>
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
    double gControllerOpacity = 90.0;                  // button bar opacity, percent
    double gBtnUnitX = 1.0, gBtnUnitY = 1.0;           // canonical units per toolbar pixel
    barry_toolbar::Layout gToolbarLayout;              // last shared drawing/hit-test layout
    bool   gToolbarLayoutValid = false;                // the last Draw built a finite layout
    ViewerProjection gViewerProjection;                // actual GL viewport projection, when available
    bool   gHoverInsertValid = false;                  // ADD PT preview is visible
    std::size_t gHoverInsertAt = 0;                    // insertion index in gPoints
    int    gHoverInsertEdge = -1;                      // hovered polygon edge
    OfxPointD gHoverInsertShape = { 0.0, 0.0 };        // preview in shape space
    OfxPointD gHoverInsertRaw = { 0.0, 0.0 };          // last cursor position in display space
    int    gHoverPointIndex = -1;                      // existing point under the cursor
    bool   gShiftToggleArmed = false;                  // Shift pressed without a drag
    bool   gShiftToggleUsed = false;                   // Shift used by a click/drag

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
    state.gShiftToggleArmed = false;
    state.gShiftToggleUsed = false;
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
#define gControllerOpacity (gState.gControllerOpacity)
#define gBtnUnitX (gState.gBtnUnitX)
#define gBtnUnitY (gState.gBtnUnitY)
#define gToolbarLayout (gState.gToolbarLayout)
#define gToolbarLayoutValid (gState.gToolbarLayoutValid)
#define gViewerProjection (gState.gViewerProjection)
#define gHoverInsertValid (gState.gHoverInsertValid)
#define gHoverInsertAt (gState.gHoverInsertAt)
#define gHoverInsertEdge (gState.gHoverInsertEdge)
#define gHoverInsertShape (gState.gHoverInsertShape)
#define gHoverInsertRaw (gState.gHoverInsertRaw)
#define gHoverPointIndex (gState.gHoverPointIndex)
#define gShiftToggleArmed (gState.gShiftToggleArmed)
#define gShiftToggleUsed (gState.gShiftToggleUsed)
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
#define gCornerMul (gState.gCornerMul)
#define gTrack (gState.gTrack)
#define gTrackActive (gState.gTrackActive)

static void clearHoverInsertion()
{
    gHoverInsertValid = false;
    gHoverInsertAt = 0;
    gHoverInsertEdge = -1;
    gHoverInsertShape = OfxPointD{ 0.0, 0.0 };
    gHoverInsertRaw = OfxPointD{ 0.0, 0.0 };
    gHoverPointIndex = -1;
}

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

static void requestOverlayRedraw(const void *handle)
{
    if (handle && gInteractHost && gInteractHost->interactRedraw)
        gInteractHost->interactRedraw((OfxInteractHandle) handle);
}

static void clearHoverInsertionAndRedraw(const void *handle)
{
    const bool hadHover = gHoverInsertValid || gHoverPointIndex >= 0;
    clearHoverInsertion();
    if (hadHover)
        requestOverlayRedraw(handle);
}

// Toggle ADD PT through the same parameter path as the toolbar. Legacy Crop
// and Edge values are cleared so they cannot take precedence over the new mode.
static bool toggleAddPointMode(const void *inst, OfxPropertySetHandle inArgs,
                               const void *handle)
{
    if (!inst || !gEffectHost || !gParamHost || !gPropHost)
        return false;
    OfxParamSetHandle paramSet = nullptr;
    gEffectHost->getParamSet((OfxImageEffectHandle) inst, &paramSet);
    if (!paramSet)
        return false;
    double time = 0.0;
    gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &time);
    const ParamValues values(paramSet, time);
    const bool next = !values.getBool(pname::kAddPointMode, gAddPointMode);
    gParamHost->paramEditBegin(paramSet, "Toggle Add Point");
    values.setBool(pname::kAddPointMode, next);
    values.setBool(pname::kCropMode, false);
    values.setBool(pname::kEdgeEditMode, false);
    gParamHost->paramEditEnd(paramSet);
    gAddPointMode = next;
    gCropMode = false;
    gEdgeEditMode = false;
    clearHoverInsertion();
    requestOverlayRedraw(handle);
    uiLog("ui: shift toggled add point=%d", next ? 1 : 0);
    return true;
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

// CROP and the hidden legacy Edge parameter describe the same operation.
// ADD PT takes precedence if an old project has both modes enabled.
static bool cropActive()
{
    return edgeEditActive(gAddPointMode, gCropMode, gEdgeEditMode);
}

// Normal Resize mode is the Figma-style whole-shape transform. Vertex editing
// is an explicit advanced mode: Add Point, Crop/legacy Edge, or Resize off.
// This keeps ordinary transform clicks from grabbing a vertex by accident.
static bool pointEditMode()
{
    return gAddPointMode || cropActive() || !gResizeMode;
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

// Forward transform matching displayToShapeDragged, used to snap neighboring
// points in the same display space as the cursor.
static OfxPointD shapeToDisplayDragged(const OfxPointD &p)
{
    const double sx = gDragScaleX0 != 0.0 ? gDragScaleX0 : 1.0;
    const double sy = gDragScaleY0 != 0.0 ? gDragScaleY0 : 1.0;
    const double dx = (p.x - gDragCenX0) * sx;
    const double dy = (p.y - gDragCenY0) * sy;
    return OfxPointD{ gDragCenX0 + dx * gDragRotCos0 - dy * gDragRotSin0 + gDragOffX0,
                      gDragCenY0 + dx * gDragRotSin0 + dy * gDragRotCos0 + gDragOffY0 };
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

// ---------------------------------------------------------------------------
// Overlay drawing backends
// Resolve 21 can provide a DrawSuite (V2) or a legacy OpenGL overlay (V1).
// Both backends consume the same canonical primitives. OpenGL is loaded
// dynamically so headless hosts and non-Resolve builds do not need a GL SDK.
// ---------------------------------------------------------------------------
enum OverlayDrawApi { OverlayDrawSuite, OverlayOpenGL };
static OverlayDrawApi gOverlayDrawApi = OverlayDrawSuite;

#if defined(_WIN32)
#define BARRY_GL_CALL __stdcall
#else
#define BARRY_GL_CALL
#endif

class OverlayGL {
public:
    using GetContext = void * (BARRY_GL_CALL *)();
    using Begin = void (BARRY_GL_CALL *)(unsigned int);
    using End = void (BARRY_GL_CALL *)();
    using Vertex = void (BARRY_GL_CALL *)(double, double);
    using Colour = void (BARRY_GL_CALL *)(float, float, float, float);
    using Width = void (BARRY_GL_CALL *)(float);
    using Push = void (BARRY_GL_CALL *)(unsigned int);
    using Disable = void (BARRY_GL_CALL *)(unsigned int);
    using Enable = void (BARRY_GL_CALL *)(unsigned int);
    using BlendFunc = void (BARRY_GL_CALL *)(unsigned int, unsigned int);
    using GetDouble = void (BARRY_GL_CALL *)(unsigned int, double *);
    using GetInt = void (BARRY_GL_CALL *)(unsigned int, int *);

    OverlayGL()
    {
#if defined(_WIN32)
        library = LoadLibraryW(L"opengl32.dll");
        auto symbol = [this](const char *name) -> void * {
            return library ? reinterpret_cast<void *>(GetProcAddress(library, name)) : nullptr;
        };
        getContext = reinterpret_cast<GetContext>(symbol("wglGetCurrentContext"));
#else
#if defined(__APPLE__)
        library = dlopen("/System/Library/Frameworks/OpenGL.framework/Versions/Current/OpenGL",
                         RTLD_LAZY | RTLD_LOCAL);
        if (!library)
            library = dlopen("libOpenGL.dylib", RTLD_LAZY | RTLD_LOCAL);
#else
        library = dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);
#endif
        auto symbol = [this](const char *name) -> void * {
            return library ? dlsym(library, name) : nullptr;
        };
#if defined(__APPLE__)
        getContext = reinterpret_cast<GetContext>(symbol("CGLGetCurrentContext"));
#else
        getContext = reinterpret_cast<GetContext>(symbol("glXGetCurrentContext"));
#endif
#endif
        begin = reinterpret_cast<Begin>(symbol("glBegin"));
        end = reinterpret_cast<End>(symbol("glEnd"));
        vertex = reinterpret_cast<Vertex>(symbol("glVertex2d"));
        colour = reinterpret_cast<Colour>(symbol("glColor4f"));
        width = reinterpret_cast<Width>(symbol("glLineWidth"));
        push = reinterpret_cast<Push>(symbol("glPushAttrib"));
        pop = reinterpret_cast<End>(symbol("glPopAttrib"));
        disable = reinterpret_cast<Disable>(symbol("glDisable"));
        enable = reinterpret_cast<Enable>(symbol("glEnable"));
        blendFunc = reinterpret_cast<BlendFunc>(symbol("glBlendFunc"));
        getDouble = reinterpret_cast<GetDouble>(symbol("glGetDoublev"));
        getInt = reinterpret_cast<GetInt>(symbol("glGetIntegerv"));
    }

    ~OverlayGL()
    {
#if defined(_WIN32)
        if (library) FreeLibrary(library);
#else
        if (library) dlclose(library);
#endif
    }

    bool hasContext() const
    {
        return getContext && getContext() != nullptr;
    }

    bool hasDrawing() const
    {
        return hasContext() && begin && end && vertex && colour && width &&
               push && pop && disable && enable && blendFunc;
    }

    bool readProjection(ViewerProjection &out, double reportedX, double reportedY)
    {
        if (!hasContext() || !getDouble || !getInt)
            return false;
        double model[16] = {};
        double projection[16] = {};
        int viewport[4] = {};
        getDouble(0x0BA6u, model);  // GL_MODELVIEW_MATRIX
        getDouble(0x0BA7u, projection); // GL_PROJECTION_MATRIX
        getInt(0x0BA2u, viewport);  // GL_VIEWPORT
        ViewerProjection candidate;
        if (!viewerProjectionFromGl(model, projection, viewport, candidate))
            return false;
        candidate.reportedScaleX = reportedX;
        candidate.reportedScaleY = reportedY;
        // For the V1 OpenGL interact, the host guarantees that these matrices
        // belong to the viewer. Use them directly, as BarryBgRemover does;
        // PixelScale is only a fallback/cache-freshness hint, not a reason to
        // reject a valid viewer projection.
        out = candidate;
        return true;
    }

    void beginFrame()
    {
        if (frameActive || !hasDrawing())
            return;
        // GL_CURRENT_BIT | GL_LINE_BIT | GL_POLYGON_BIT | GL_ENABLE_BIT |
        // GL_COLOR_BUFFER_BIT. Restore all host state when Draw returns.
        push(0x00000001u | 0x00000004u | 0x00000008u |
             0x00002000u | 0x00004000u);
        disable(0x0B71u); // GL_DEPTH_TEST
        disable(0x0B50u); // GL_LIGHTING
        disable(0x0DE1u); // GL_TEXTURE_2D
        disable(0x0B44u); // GL_CULL_FACE
        disable(0x0BC0u); // GL_ALPHA_TEST
        disable(0x0B60u); // GL_FOG
        enable(0x0BE2u);  // GL_BLEND
        blendFunc(0x0302u, 0x0303u); // SRC_ALPHA, ONE_MINUS_SRC_ALPHA
        frameActive = true;
    }

    void endFrame()
    {
        if (!frameActive)
            return;
        pop();
        frameActive = false;
    }

    void setColour(const OfxRGBAColourF *value)
    {
        if (frameActive && value && colour)
            colour(value->r, value->g, value->b, value->a);
    }

    void setLineWidth(float value)
    {
        if (frameActive && width && std::isfinite(value) && value > 0.0f)
            width(value);
    }

    void draw(OfxDrawPrimitive primitive, const OfxPointD *points, int count)
    {
        if (!frameActive || !points || count <= 0)
            return;
        unsigned int mode = 0;
        switch (primitive) {
        case kOfxDrawPrimitiveLines: mode = 0x0001u; break;       // GL_LINES
        case kOfxDrawPrimitiveLineStrip: mode = 0x0003u; break;   // GL_LINE_STRIP
        case kOfxDrawPrimitiveLineLoop: mode = 0x0002u; break;    // GL_LINE_LOOP
        case kOfxDrawPrimitivePolygon: mode = 0x0009u; break;     // GL_POLYGON
        case kOfxDrawPrimitiveRectangle:
            if (count != 2) return;
            mode = 0x0007u; break;                               // GL_QUADS
        case kOfxDrawPrimitiveEllipse:
            // The current overlay does not use ellipse primitives. Keep this
            // backend explicit rather than silently drawing a filled shape.
            return;
        }
        if (mode == 0)
            return;
        begin(mode);
        if (primitive == kOfxDrawPrimitiveRectangle) {
            const double x0 = points[0].x, y0 = points[0].y;
            const double x1 = points[1].x, y1 = points[1].y;
            vertex(x0, y0); vertex(x1, y0); vertex(x1, y1); vertex(x0, y1);
        } else {
            for (int i = 0; i < count; ++i)
                vertex(points[i].x, points[i].y);
        }
        end();
    }

private:
#if defined(_WIN32)
    HMODULE library = nullptr;
#else
    void *library = nullptr;
#endif
    GetContext getContext = nullptr;
    Begin begin = nullptr;
    End end = nullptr;
    Vertex vertex = nullptr;
    Colour colour = nullptr;
    Width width = nullptr;
    Push push = nullptr;
    End pop = nullptr;
    Disable disable = nullptr;
    Enable enable = nullptr;
    BlendFunc blendFunc = nullptr;
    GetDouble getDouble = nullptr;
    GetInt getInt = nullptr;
    bool frameActive = false;
};

static OverlayGL &overlayGL()
{
    static OverlayGL gl;
    return gl;
}

static bool overlayUseOpenGL()
{
    return gOverlayDrawApi == OverlayOpenGL;
}

static void overlaySetColour(OfxDrawContextHandle ctx, const OfxRGBAColourF *colour)
{
    if (overlayUseOpenGL()) {
        overlayGL().setColour(colour);
    } else if (gDrawHost && gDrawHost->setColour) {
        gDrawHost->setColour(ctx, colour);
    }
}

static void overlaySetLineWidth(OfxDrawContextHandle ctx, float width)
{
    if (overlayUseOpenGL()) {
        overlayGL().setLineWidth(width);
    } else if (gDrawHost && gDrawHost->setLineWidth) {
        gDrawHost->setLineWidth(ctx, width);
    }
}

static void overlayDraw(OfxDrawContextHandle ctx, OfxDrawPrimitive primitive,
                        const OfxPointD *points, int count)
{
    if (overlayUseOpenGL()) {
        overlayGL().draw(primitive, points, count);
    } else if (gDrawHost && gDrawHost->draw) {
        gDrawHost->draw(ctx, primitive, points, count);
    }
}

static bool overlayDrawText(OfxDrawContextHandle ctx, const char *text,
                            const OfxPointD *position, int alignment)
{
    if (!overlayUseOpenGL() && gDrawHost && gDrawHost->drawText)
        return gDrawHost->drawText(ctx, text, position, alignment) == kOfxStatOK;
    return false;
}

// Cache the actual viewer projection at Draw. Pen events never issue GL calls.
// If a host temporarily has no context, retain the last projection only while
// PixelScale is unchanged; a zoom without a new projection invalidates it.
static void updateViewerProjection(double psx, double psy)
{
    // Only the V1 OpenGL interact guarantees a current viewer GL context.
    // Do not mistake an unrelated context during a V2 DrawSuite call for the
    // Resolve viewer.
    if (!overlayUseOpenGL()) {
        gViewerProjection.valid = false;
        return;
    }
    ViewerProjection candidate;
    const bool haveContext = overlayGL().hasContext();
    if (haveContext && overlayGL().readProjection(candidate, psx, psy)) {
        if (!gViewerProjection.valid ||
            !viewerProjectionMatchesReportedScale(gViewerProjection, psx, psy) ||
            std::fabs(gViewerProjection.originX - candidate.originX) > 1e-6 ||
            std::fabs(gViewerProjection.originY - candidate.originY) > 1e-6) {
            uiLog("ui: viewer projection updated origin=(%.6f,%.6f) scale=(%.6f,%.6f) reported=(%.6f,%.6f) viewport=(%d,%d,%d,%d)",
                  candidate.originX, candidate.originY,
                  candidate.pixelScaleX, candidate.pixelScaleY, psx, psy,
                  candidate.viewportX, candidate.viewportY,
                  candidate.viewportWidth, candidate.viewportHeight);
        }
        gViewerProjection = candidate;
        return;
    }

    // A present but unusable/inconsistent context must not leave a stale
    // projection active. With no context, retain the last Draw geometry only
    // while OFX reports the same zoom; PenDown never issues GL calls.
    if (gViewerProjection.valid &&
        (haveContext || !viewerProjectionMatchesReportedScale(gViewerProjection, psx, psy))) {
        gViewerProjection.valid = false;
        gToolbarLayoutValid = false;
        uiLog(haveContext
                  ? "ui: viewer projection rejected; using no projected anchor"
                  : "ui: viewer projection invalidated by zoom without GL matrices");
    }
}

class OverlayEntryGuard {
public:
    OverlayEntryGuard(bool useOpenGL, const char *action) : openGL_(useOpenGL)
    {
        gOverlayDrawApi = useOpenGL ? OverlayOpenGL : OverlayDrawSuite;
        if (openGL_ && action && strcmp(action, kOfxInteractActionDraw) == 0)
            overlayGL().beginFrame();
    }
    ~OverlayEntryGuard()
    {
        if (openGL_ && gOverlayDrawApi == OverlayOpenGL)
            overlayGL().endFrame();
        gOverlayDrawApi = OverlayDrawSuite;
    }
private:
    bool openGL_;
};

// Draw one small square handle centered on a display position. The first
// pass fills the face; the second pass draws its outline.
static void drawSquareHandle(OfxDrawContextHandle ctx, const OfxPointD &c, double half,
                             bool filled = false)
{
    OfxPointD sq[4] = { { c.x - half, c.y - half }, { c.x + half, c.y - half },
                        { c.x + half, c.y + half }, { c.x - half, c.y + half } };
    overlayDraw(ctx, filled ? kOfxDrawPrimitivePolygon : kOfxDrawPrimitiveLineLoop, sq, 4);
}

// Toolbar rectangles use canonical display coordinates. Drawing and hit-testing
// consume the same three-control layout.
using OverlayRect = barry_toolbar::Rect;
constexpr int kToolbarButtonCount = barry_toolbar::kButtonCount;
constexpr float kGuideLineWidth = 2.0f;

// The control box is one row of three 96x36-pixel cells. A validated GL
// projection puts its origin at the actual viewer bottom-left plus an
// eight-screen-pixel margin. Without a compatible GL viewport, use the
// canonical image bottom-left as a safe fallback. The old shape-relative
// position parameter is retained for saved projects but deliberately ignored.
static bool overlayButtonRects(double psx, double psy,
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

    const bool useProjection = gViewerProjection.valid;
    // BarryBgRemover uses the scale derived from the actual GL matrices. This
    // keeps the toolbar at the same viewport size even when Resolve's reported
    // PixelScale differs from the GL projection.
    const double layoutPsx = useProjection ? gViewerProjection.pixelScaleX : psx;
    const double layoutPsy = useProjection ? gViewerProjection.pixelScaleY : psy;
    const double marginX = barry_toolbar::kMargin * layoutPsx;
    const double marginY = barry_toolbar::kMargin * layoutPsy;

    double x = marginX;
    double y = marginY;
    if (useProjection) {
        x = gViewerProjection.originX + marginX;
        y = gViewerProjection.originY + marginY;
    }

    barry_toolbar::Layout layout;
    if (!barry_toolbar::makeLayout(x, y, layoutPsx, layoutPsy, gControllerSize,
                                   gControllerLabels, layout)) {
        uiLog("ui: toolbar layout failed panel=(%.3f,%.3f) scale=(%.6f,%.6f) size=%.1f",
              x, y, layoutPsx, layoutPsy, gControllerSize);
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

    OfxPointD center = { (r.x0 + r.x1) * 0.5, (r.y0 + r.y1) * 0.5 };
    if (overlayDrawText(ctx, label, &center,
                        kOfxDrawTextAlignmentCenterH | kOfxDrawTextAlignmentCenterV))
        return;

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
                overlayDraw(ctx, kOfxDrawPrimitiveRectangle, cell, 2);
            }
        }
    }
}

// Draw the three real viewer controls. LOCK proportions and button-name
// preferences remain Inspector options, not additional screen buttons.
static void drawOverlayButtons(OfxDrawContextHandle ctx,
                               const OverlayRect r[kToolbarButtonCount],
                               const OverlayRect *panel)
{
    // BarryBgRemover has a dark, opaque background behind its controls. Draw
    // an enclosing panel as well as the individual faces so the toolbar stays
    // readable over bright footage and across the gaps between buttons.
    if (panel) {
        OfxRGBAColourF panelFace = { 0.025f, 0.030f, 0.040f, 1.0f };
        OfxPointD panelCorners[2] = { { panel->x0, panel->y0 },
                                      { panel->x1, panel->y1 } };
        overlaySetColour(ctx, &panelFace);
        overlayDraw(ctx, kOfxDrawPrimitiveRectangle, panelCorners, 2);
    }
    const bool on[kToolbarButtonCount] = {
        gResizeMode, gAddPointMode, gShowHandles
    };
    const float op = (float) std::max(0.2, std::min(1.0, gControllerOpacity / 100.0));
    OfxRGBAColourF white  = { 1.00f, 1.00f, 1.00f, op };
    OfxRGBAColourF green  = { 0.35f, 1.00f, 0.45f, op };
    OfxRGBAColourF yellow = { 1.00f, 0.80f, 0.10f, op };
    OfxRGBAColourF border = { 0.65f, 0.70f, 0.75f, op };
    OfxRGBAColourF face   = { 0.045f, 0.055f, 0.07f, 1.0f };

    for (int i = 0; i < kToolbarButtonCount; ++i) {
        const bool isOn = on[i];
        OfxPointD corners[2] = { { r[i].x0, r[i].y0 }, { r[i].x1, r[i].y1 } };
        overlaySetColour(ctx, &face);
        overlayDraw(ctx, kOfxDrawPrimitiveRectangle, corners, 2);

        OfxPointD edge[4] = { { r[i].x0, r[i].y0 }, { r[i].x1, r[i].y0 },
                              { r[i].x1, r[i].y1 }, { r[i].x0, r[i].y1 } };
        overlaySetColour(ctx, isOn ? &yellow : &border);
        overlaySetLineWidth(ctx, 1.0f);
        overlayDraw(ctx, kOfxDrawPrimitiveLineLoop, edge, 4);

        const char *text = gControllerLabels ? barry_toolbar::label(i)
                                             : barry_toolbar::shortLabel(i);
        overlaySetColour(ctx, isOn ? &green : &white);
        drawButtonText(ctx, text, r[i]);
    }
    static unsigned long uiToolbarDrawSequence = 0;
    if (panel && (uiToolbarDrawSequence++ % 30 == 0))
        uiLog("ui: toolbar drawn panel=(%.2f,%.2f)-(%.2f,%.2f) buttons=%d",
              panel->x0, panel->y0, panel->x1, panel->y1, kToolbarButtonCount);
}

// One control point: white normally, yellow on hover, orange while dragged.
static void drawPointMarker(OfxDrawContextHandle ctx, const OfxPointD &c, double rx, double ry,
                            bool active, bool hover)
{
    OfxPointD perim[8];
    for (int i = 0; i < 8; ++i) {
        double a = i * 3.14159265358979323846 / 4.0;
        perim[i].x = c.x + rx * std::cos(a);
        perim[i].y = c.y + ry * std::sin(a);
    }
    OfxRGBAColourF fill  = { 1.0f, 1.0f, 1.0f, 0.95f };
    OfxRGBAColourF fillA = { 1.0f, 0.62f, 0.0f, 1.0f };
    OfxRGBAColourF fillH = { 1.0f, 0.80f, 0.10f, 1.0f };
    OfxRGBAColourF rim   = { 0.62f, 0.64f, 0.68f, 1.0f };
    OfxRGBAColourF rimA  = { 0.25f, 0.12f, 0.0f, 1.0f };
    OfxRGBAColourF rimH  = { 0.25f, 0.18f, 0.0f, 1.0f };
    overlaySetColour(ctx, active ? &fillA : (hover ? &fillH : &fill));
    overlayDraw(ctx, kOfxDrawPrimitivePolygon, perim, 8);
    overlaySetColour(ctx, active ? &rimA : (hover ? &rimH : &rim));
    overlaySetLineWidth(ctx, kGuideLineWidth);
    overlayDraw(ctx, kOfxDrawPrimitiveLineLoop, perim, 8);
}

// Yellow preview shown while ADD PT hovers near an edge. It marks the exact
// projected point that the next click will insert.
static void drawInsertionPreview(OfxDrawContextHandle ctx, const OfxPointD &c,
                                 double rx, double ry)
{
    OfxPointD perim[12];
    for (int i = 0; i < 12; ++i) {
        const double a = i * 3.14159265358979323846 / 6.0;
        perim[i].x = c.x + rx * std::cos(a);
        perim[i].y = c.y + ry * std::sin(a);
    }
    OfxRGBAColourF fill = { 1.0f, 0.80f, 0.10f, 0.30f };
    OfxRGBAColourF rim  = { 1.0f, 0.80f, 0.10f, 1.0f };
    overlaySetColour(ctx, &fill);
    overlayDraw(ctx, kOfxDrawPrimitivePolygon, perim, 12);
    overlaySetColour(ctx, &rim);
    overlaySetLineWidth(ctx, kGuideLineWidth);
    overlayDraw(ctx, kOfxDrawPrimitiveLineLoop, perim, 12);
    OfxPointD cross[4] = {
        { c.x - rx * 1.5, c.y }, { c.x + rx * 1.5, c.y },
        { c.x, c.y - ry * 1.5 }, { c.x, c.y + ry * 1.5 }
    };
    overlayDraw(ctx, kOfxDrawPrimitiveLines, cross, 4);
}

// Draw one small diamond handle (line loop), used for edge midpoints.
static void drawDiamondHandle(OfxDrawContextHandle ctx, const OfxPointD &c, double half)
{
    OfxPointD dm[4] = { { c.x, c.y - half }, { c.x + half, c.y },
                        { c.x, c.y + half }, { c.x - half, c.y } };
    overlayDraw(ctx, kOfxDrawPrimitiveLineLoop, dm, 4);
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

// Update point/edge hover feedback from the same display-space polygons used
// by PenDown. Returns true when the host needs a redraw to show/hide/move it.
static bool updateHoverInsertion(const std::vector<OfxPointD> &dispPoints,
                                 const OfxPointD &rawPen,
                                 double scaleX, double scaleY)
{
    const bool oldValid = gHoverInsertValid;
    const std::size_t oldAt = gHoverInsertAt;
    const int oldEdge = gHoverInsertEdge;
    const OfxPointD oldShape = gHoverInsertShape;
    const int oldPointIndex = gHoverPointIndex;
    clearHoverInsertion();

    const bool changed = oldValid || oldPointIndex >= 0;
    gHoverInsertRaw = rawPen;
    if (gTrackActive || dispPoints.empty())
        return changed;

    // Existing vertices take precedence over edge insertion. Besides showing
    // the insertion preview only when appropriate, this gives the point its
    // own hover colour in every point-editing mode.
    if (pointEditMode()) {
        const double pointRadiusX = 10.0 * std::max(scaleX, 1e-9);
        const double pointRadiusY = 10.0 * std::max(scaleY, 1e-9);
        for (std::size_t i = 0; i < dispPoints.size(); ++i) {
            const double dx = (dispPoints[i].x - rawPen.x) / pointRadiusX;
            const double dy = (dispPoints[i].y - rawPen.y) / pointRadiusY;
            if (dx * dx + dy * dy <= 1.0) {
                gHoverPointIndex = (int) i;
                return changed || oldPointIndex != gHoverPointIndex;
            }
        }
    }

    if (!gAddPointMode || dispPoints.size() < 2 ||
        dispPoints.size() >= kMaxPts || gSlots.size() >= kMaxPts)
        return changed;

    const double radius = 12.0 * std::max(scaleX, scaleY);
    EdgeInsertion<OfxPointD> insertion;
    if (!nearestEdgeInsertion(dispPoints, rawPen, radius, insertion))
        return changed;

    const OfxPointD shapePoint = displayToShape(insertion.point);
    gHoverInsertValid = true;
    gHoverInsertAt = insertion.insertAt;
    gHoverInsertEdge = (int) insertion.edge;
    gHoverInsertShape = shapePoint;
    return changed || !oldValid || oldAt != gHoverInsertAt || oldEdge != gHoverInsertEdge ||
           std::fabs(oldShape.x - shapePoint.x) > 1e-9 ||
           std::fabs(oldShape.y - shapePoint.y) > 1e-9;
}

// Shared overlay implementation. V2 uses DrawSuite; V1 uses the dynamically
// loaded OpenGL backend. The entry guard keeps backend state scoped to a call.
static OfxStatus overlayMainImpl(const char *action, const void *handle,
                                 OfxPropertySetHandle inArgs,
                                 OfxPropertySetHandle /*outArgs*/, bool useOpenGL)
{
    OverlayEntryGuard entryGuard(useOpenGL, action);
    if (strcmp(action, kOfxActionCreateInstance) == 0 ||
        strcmp(action, kOfxActionDestroyInstance) == 0) {
        char actionLine[256];
        snprintf(actionLine, sizeof(actionLine), "%s: %s",
                 useOpenGL ? "overlayV1" : "overlayV2", action);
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
        gShiftToggleArmed = false;
        gShiftToggleUsed = false;
        clearHoverInsertionAndRedraw(handle);
        return kOfxStatOK;
    }
    if (strcmp(action, kOfxInteractActionLoseFocus) == 0) {
        // Resolve can move focus to the Inspector or another panel during a
        // canvas click. That must not deselect the shape or make its overlay
        // disappear. A different instance that gains focus will select itself.
        uiLog("ui: lose focus instance=%p selected=%p", inst, gSelectedInstance);
        if (gSelectedInstance == inst)
            cancelDrag(gState);
        gShiftToggleArmed = false;
        gShiftToggleUsed = false;
        clearHoverInsertionAndRedraw(handle);
        return kOfxStatOK;
    }

    // A tap of Shift toggles ADD PT on release. If Shift was used for a
    // click or drag, the tap is consumed instead so existing Shift modifiers
    // (axis constraints, proportional resize, rotation snapping, and
    // Shift+click append) keep their original behaviour.
    if (strcmp(action, kOfxInteractActionKeyDown) == 0 ||
        strcmp(action, kOfxInteractActionKeyRepeat) == 0 ||
        strcmp(action, kOfxInteractActionKeyUp) == 0) {
        int keySym = 0;
        gPropHost->propGetInt(inArgs, kOfxPropKeySym, 0, &keySym);
        bool shiftKey = keySym == kOfxKey_Shift_L || keySym == kOfxKey_Shift_R;
#if defined(_WIN32)
        shiftKey = shiftKey || keySym == VK_SHIFT || keySym == VK_LSHIFT || keySym == VK_RSHIFT;
#endif
        if (!shiftKey)
            return kOfxStatReplyDefault;

        if (strcmp(action, kOfxInteractActionKeyDown) == 0) {
            if (gDragMode != DM_None || gDragIndex >= 0) {
                // Shift pressed during an existing drag is a modifier, not a
                // request to toggle the editing mode.
                gShiftToggleArmed = false;
                gShiftToggleUsed = true;
            } else if (!gShiftToggleArmed) {
                gShiftToggleArmed = true;
                gShiftToggleUsed = false;
            }
            return kOfxStatReplyDefault;
        }
        if (strcmp(action, kOfxInteractActionKeyRepeat) == 0)
            return kOfxStatReplyDefault;

        const bool toggle = gShiftToggleArmed && !gShiftToggleUsed &&
                            gDragMode == DM_None && gDragIndex < 0;
        gShiftToggleArmed = false;
        gShiftToggleUsed = false;
        if (toggle)
            (void) toggleAddPointMode(inst, inArgs, handle);
        // Do not trap the modifier event: Resolve still needs the key-up to
        // clear its own Shift state for subsequent drags.
        return kOfxStatReplyDefault;
    }

    // ---------------------------------------------------------------- Draw
    const bool isDraw = strcmp(action, kOfxInteractActionDraw) == 0;
    const bool drawReady = isDraw &&
        (overlayUseOpenGL() ? overlayGL().hasDrawing() : gDrawHost != nullptr);
    if (isDraw && !drawReady) {
        gToolbarLayoutValid = false;
        gViewerProjection.valid = false;
        clearHoverInsertion();
        uiLog("ui: draw unavailable backend=%s instance=%p",
              overlayUseOpenGL() ? "opengl" : "drawSuite", inst);
    }
    if (drawReady) {
        // V2 receives a DrawSuite context; V1 uses the current OpenGL context.
        OfxDrawContextHandle ctx = nullptr;
        if (!overlayUseOpenGL()) {
            void *ctxPtr = nullptr;
            gPropHost->propGetPointer(inArgs, kOfxInteractPropDrawContext, 0, &ctxPtr);
            ctx = (OfxDrawContextHandle) ctxPtr;
        }
        if (!gSelectedInstance ||
            gOverlayStates.find(gSelectedInstance) == gOverlayStates.end())
            gSelectedInstance = inst;
        const bool canvasSelected = gSelectedInstance == inst;
        if (!canvasSelected)
            gToolbarLayoutValid = false;

        double viewScale[2] = { 1.0, 1.0 };
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &viewScale[0]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &viewScale[1]);
        updateViewerProjection(viewScale[0], viewScale[1]);

        if (!loadPolygonParam(inArgs, inst)) {
            clearHoverInsertion();
            logLine("draw: could not load effect parameters");
            uiLog("ui: draw parameter load failed instance=%p", inst);
            return kOfxStatReplyDefault;
        }
        // A redraw can be caused by an Inspector edit rather than PenMotion.
        // Recompute an existing preview from the latest geometry and cursor.
        if (pointEditMode() && !gTrackActive &&
            (gHoverInsertValid || gHoverPointIndex >= 0)) {
            const OfxPointD hoverRaw = gHoverInsertRaw;
            std::vector<OfxPointD> hoverPoints = gPoints;
            for (OfxPointD &point : hoverPoints)
                point = shapeToDisplay(point);
            updateHoverInsertion(hoverPoints, hoverRaw, viewScale[0], viewScale[1]);
        }
        if (!pointEditMode() || gTrackActive)
            clearHoverInsertion();
        static unsigned long uiDrawSequence = 0;
        if (!canvasSelected || (uiDrawSequence++ % 30 == 0))
            uiLog("ui: draw backend=%s instance=%p selected=%p canvas=%d ctx=%p points=%zu track=%d layoutValid=%d toolbar=%s",
                  overlayUseOpenGL() ? "opengl" : "drawSuite",
                  inst, gSelectedInstance, canvasSelected, ctx, gPoints.size(), gTrackActive, gToolbarLayoutValid,
                  canvasSelected ? "requested" : "suppressed-selection");

        // Shape keyframes in use: geometry is view-only. Keep the viewer controls
        // available; picking Custom in the Shape dropdown gives you points to edit.
        if (gTrackActive) {

            // The blended outline is view-only, but the real viewer controls
            // remain available while the outline is empty or animating.
            if (canvasSelected) {
                double ps[2] = { 1.0, 1.0 };
                gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &ps[0]);
                gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &ps[1]);
                OverlayRect rects[kToolbarButtonCount], panel;
                if (overlayButtonRects(ps[0], ps[1], rects, &panel))
                    drawOverlayButtons(ctx, rects, &panel);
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

        double pscale[2] = { 1.0, 1.0 };
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &pscale[0]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &pscale[1]);

        // Fewer than three points is not a renderable polygon. Do not draw a
        // two-point line with an inherited colour; its handles remain visible.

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
                    overlaySetColour(ctx, &boxCol);
                    overlaySetLineWidth(ctx, kGuideLineWidth);
                    overlayDraw(ctx, kOfxDrawPrimitiveLineLoop, bc, 4);
                }

                double half = 5.0 * pscale[0];    // ~10 screen px square handle
                OfxRGBAColourF hdFill = { 0.06f, 0.06f, 0.08f, 0.96f };
                OfxRGBAColourF hdEdge = { 0.62f, 0.64f, 0.68f, 1.0f };
                overlaySetColour(ctx, &hdFill);
                overlaySetLineWidth(ctx, kGuideLineWidth);
                if (gResizeMode && !cropActive()) {
                    for (int i = 0; i < 8; ++i)
                        drawSquareHandle(ctx, disp[i], half, true);
                    overlaySetColour(ctx, &hdEdge);
                    overlaySetLineWidth(ctx, kGuideLineWidth);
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
                        overlaySetColour(ctx, &hdFill);
                        overlayDraw(ctx, kOfxDrawPrimitivePolygon, perim, 12);
                        overlaySetColour(ctx, &hdEdge);
                        overlaySetLineWidth(ctx, kGuideLineWidth);
                        overlayDraw(ctx, kOfxDrawPrimitiveLineLoop, perim, 12);
                        OfxPointD cross[4] = {
                            { centerDisp.x - 4.5 * pscale[0], centerDisp.y }, { centerDisp.x + 4.5 * pscale[0], centerDisp.y },
                            { centerDisp.x, centerDisp.y - 4.5 * pscale[1] }, { centerDisp.x, centerDisp.y + 4.5 * pscale[1] }
                        };
                        overlayDraw(ctx, kOfxDrawPrimitiveLines, cross, 4);
                    }
                    // rotation: stem + black disc with light rim and centre dot
                    if (gResizeMode && !cropActive()) {
                        double avgPs = (pscale[0] + pscale[1]) * 0.5;
                        OfxPointD rot = rotationHandleDisplay(centerDisp, disp[5], avgPs);
                        OfxPointD stem[2] = { disp[5], rot };
                        OfxRGBAColourF stemCol = { 0.55f, 0.57f, 0.62f, 0.95f };
                        overlaySetColour(ctx, &stemCol);
                        overlaySetLineWidth(ctx, kGuideLineWidth);
                        overlayDraw(ctx, kOfxDrawPrimitiveLines, stem, 2);
                        OfxPointD perim[12];
                        double rx = 8.0 * pscale[0], ry = 8.0 * pscale[1];
                        for (int k = 0; k < 12; ++k) {
                            double ang = k * 3.14159265358979323846 / 6.0;
                            perim[k].x = rot.x + rx * std::cos(ang);
                            perim[k].y = rot.y + ry * std::sin(ang);
                        }
                        overlaySetColour(ctx, &hdFill);
                        overlayDraw(ctx, kOfxDrawPrimitivePolygon, perim, 12);
                        overlaySetColour(ctx, &hdEdge);
                        overlaySetLineWidth(ctx, kGuideLineWidth);
                        overlayDraw(ctx, kOfxDrawPrimitiveLineLoop, perim, 12);
                        OfxPointD dot[8];
                        double drx = 2.5 * pscale[0], dry = 2.5 * pscale[1];
                        for (int k = 0; k < 8; ++k) {
                            double ang = k * 3.14159265358979323846 / 4.0;
                            dot[k].x = rot.x + drx * std::cos(ang);
                            dot[k].y = rot.y + dry * std::sin(ang);
                        }
                        overlayDraw(ctx, kOfxDrawPrimitivePolygon, dot, 8);
                    }
                }

                // Diamonds on edge midpoints: Crop (or the legacy Edge edit
                // checkbox / Ctrl) exposes one independent edge at a time.
                if (gPoints.size() >= 3 && (cropActive() || (ctrlHeld() && !gAddPointMode))) {
                    overlaySetColour(ctx, &hdFill);
                    overlaySetLineWidth(ctx, kGuideLineWidth);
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
                                gDragIndex == (int) i, gHoverPointIndex == (int) i);
        }

        if (canvasSelected && gAddPointMode && gHoverInsertValid) {
            const OfxPointD preview = shapeToDisplay(gHoverInsertShape);
            drawInsertionPreview(ctx, preview, 6.0 * pscale[0], 6.0 * pscale[1]);
        }

        // Colourful on-screen control panel for the selected effect. Keep it
        // visible with guides off and while a drag is in progress: hiding it
        // on PenDown makes the toolbar appear to vanish during normal clicks.
        if (canvasSelected) {
            OverlayRect rects[kToolbarButtonCount], panel;
            if (overlayButtonRects(pscale[0], pscale[1], rects, &panel))
                drawOverlayButtons(ctx, rects, &panel);
        }

        return kOfxStatOK;
    }

    // ------------------------------------------------------------- PenDown
    if (strcmp(action, kOfxInteractActionPenDown) == 0) {
        if (!loadPolygonParam(inArgs, inst)) {
            clearHoverInsertionAndRedraw(handle);
            uiLog("ui: penDown parameter load failed instance=%p", inst);
            return kOfxStatReplyDefault;
        }

        // The clicked instance owns this gesture immediately. In particular,
        // do not swallow the first drag while Resolve is changing focus: that
        // makes the shape feel as though it vanished or ignores the click.
        if (inst) selectOverlayInstance(inst);
        if (gShiftToggleArmed)
            gShiftToggleUsed = true;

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

        uiLog("ui: penDown instance=%p pen=(%.3f,%.3f) projection=%d scale=(%.6f,%.6f) points=%zu track=%d",
              inst, rawPen.x, rawPen.y, gViewerProjection.valid ? 1 : 0,
              scale[0], scale[1], gPoints.size(), gTrackActive);
        gDragIndex = -1;
        endDrag();
        clearHoverInsertionAndRedraw(handle);

        // ---- 0) On-screen control box ------------------------------------
        // Draw caches the shared layout; PenDown reuses that exact geometry.
        // All three buttons toggle Inspector parameters without starting a drag.
        {
            // Like BarryBgRemover, reuse the cached geometry from the last
            // Draw. PenDown must not rebuild or rescale a toolbar that the
            // user just saw, and it is not allowed to issue GL calls.
            OverlayRect panel = {};
            const bool haveLayout = gToolbarLayoutValid;
            if (haveLayout)
                panel = gToolbarLayout.panel;
            const int button = haveLayout
                ? barry_toolbar::buttonAt(gToolbarLayout, rawPen.x, rawPen.y) : -1;
            uiLog("ui: toolbar hit test layout=%d button=%d pen=(%.3f,%.3f) panel=(%.2f,%.2f)-(%.2f,%.2f) projection=%d",
                  haveLayout ? 1 : 0, button, rawPen.x, rawPen.y,
                  panel.x0, panel.y0, panel.x1, panel.y1,
                  gViewerProjection.valid ? 1 : 0);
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
                        auto setMode = [&](const char *name, bool &local, bool value) {
                            values.setBool(name, value);
                            local = value;
                        };
                        switch (buttonAction) {
                        case barry_toolbar::ActionResize:
                            setMode(pname::kResizeMode, gResizeMode, !gResizeMode);
                            break;
                        case barry_toolbar::ActionAddPoint: {
                            const bool next = !gAddPointMode;
                            setMode(pname::kAddPointMode, gAddPointMode, next);
                            // Modes are mutually exclusive. This also clears a
                            // legacy Edge value when ADD PT is switched off.
                            setMode(pname::kCropMode, gCropMode, false);
                            setMode(pname::kEdgeEditMode, gEdgeEditMode, false);
                            break;
                        }
                        case barry_toolbar::ActionGuides:
                            setMode(pname::kShowHandles, gShowHandles, !gShowHandles);
                            break;
                        default:
                            break;
                        }
                        gParamHost->paramEditEnd(buttonParams);
                        clearHoverInsertion();
                        requestOverlayRedraw(handle);
                        logLine("viewer button: toggle updated");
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
        const bool edgeMode = cropActive() || (ctrl && !gAddPointMode);

        // ---- 0b) ADD PT takes priority over transform gestures ----------------
        // Existing vertices remain draggable. Otherwise, insert on the closest
        // edge before Resize/Move can consume the click. The same nearest-edge
        // calculation drives the hover preview in PenMotion.
        if (gAddPointMode && dispPoints.size() >= 2) {
            const double pointRadiusX = 10.0 * std::max(scale[0], 1e-9);
            const double pointRadiusY = 10.0 * std::max(scale[1], 1e-9);
            for (size_t i = 0; i < dispPoints.size(); ++i) {
                const double dx = (dispPoints[i].x - rawPen.x) / pointRadiusX;
                const double dy = (dispPoints[i].y - rawPen.y) / pointRadiusY;
                if (dx * dx + dy * dy <= 1.0) {
                    beginDrag(DM_Point, pen, rawPen);
                    gDragIndex = (int) i;
                    clearHoverInsertion();
                    return kOfxStatOK;
                }
            }

            const double radius = 12.0 * std::max(scale[0], scale[1]);
            EdgeInsertion<OfxPointD> insertion;
            if (nearestEdgeInsertion(dispPoints, rawPen, radius, insertion)) {
                bool used[kMaxPts] = {};
                for (int s : gSlots)
                    if (s >= 0 && s < kMaxPts) used[s] = true;
                int freeSlot = -1;
                for (int s = 0; s < kMaxPts; ++s)
                    if (!used[s]) { freeSlot = s; break; }
                if (freeSlot < 0) {
                    logLine("add point: all slots used");
                    clearHoverInsertion();
                    return kOfxStatOK;
                }

                std::vector<int> newSlots = gSlots;
                newSlots.insert(newSlots.begin() + insertion.insertAt, freeSlot);
                std::string ord;
                for (size_t i = 0; i < newSlots.size(); ++i) {
                    if (i) ord += ",";
                    ord += std::to_string(newSlots[i]);
                }
                const OfxPointD insertShape = displayToShape(insertion.point);
                writeSlotPoint((OfxImageEffectHandle) inst, inArgs, freeSlot,
                               insertShape, ord.c_str());
                gSlots = newSlots;
                gPoints.insert(gPoints.begin() + insertion.insertAt, insertShape);
                clearHoverInsertion();
                beginDrag(DM_Point, insertShape, insertion.point);
                gDragIndex = (int) insertion.insertAt;
                return kOfxStatOK;
            }
        }

        // ---- 1) Rotation handle (above the box, transform-controller style)
        // Crop takes precedence on a shared edge midpoint.
        if (!cropActive() && gResizeMode && gShowHandles && bb.valid && gPoints.size() >= 2) {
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
        if (!cropActive() && gResizeMode && bb.valid && gPoints.size() >= 2 && gShowHandles) {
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

        // ---- 8) Add-point mode: Shift+click empty space to append ---------
        // A plain click on empty canvas is a selection/transform gesture, not
        // permission to change the polygon. Keep the old append capability as
        // an explicit modifier so existing Add Point users do not lose it.
        if (gAddPointMode && shiftHeld()) {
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
        static unsigned long uiMotionSequence = 0;
        if (uiMotionSequence++ % 20 == 0)
            uiLog("ui: penMotion drag=%d index=%d", gDragMode, gDragIndex);
        if (gDragMode == DM_None && gDragIndex < 0) {
            double hoverPen[2] = { 0.0, 0.0 };
            gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 0, &hoverPen[0]);
            gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 1, &hoverPen[1]);
            const OfxPointD hoverRaw{ hoverPen[0], hoverPen[1] };
            if (!pointEditMode()) {
                clearHoverInsertionAndRedraw(handle);
                return kOfxStatReplyDefault;
            }
            if (!loadPolygonParam(inArgs, inst)) {
                clearHoverInsertionAndRedraw(handle);
                return kOfxStatReplyDefault;
            }
            double hoverScale[2] = { 1.0, 1.0 };
            gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &hoverScale[0]);
            gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &hoverScale[1]);
            std::vector<OfxPointD> hoverPoints = gPoints;
            for (OfxPointD &point : hoverPoints)
                point = shapeToDisplay(point);
            const bool changed = updateHoverInsertion(hoverPoints, hoverRaw,
                                                       hoverScale[0], hoverScale[1]);
            if (changed)
                requestOverlayRedraw(handle);
            return changed ? kOfxStatOK : kOfxStatReplyDefault;
        }
        if (gShiftToggleArmed)
            gShiftToggleUsed = true;
        clearHoverInsertionAndRedraw(handle);

        double penArr[2] = { 0.0, 0.0 };
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 0, &penArr[0]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPenPosition, 1, &penArr[1]);
        OfxPointD rawPen{ penArr[0], penArr[1] };
        double dragScale[2] = { 1.0, 1.0 };
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 0, &dragScale[0]);
        gPropHost->propGetDouble(inArgs, kOfxInteractPropPixelScale, 1, &dragScale[1]);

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
            // Dragging one control point. Snap in display space before applying
            // the captured inverse transform, so the cursor and guides agree.
            if (gDragIndex < 0 || gDragIndex >= (int) gPoints.size() || gDragIndex >= (int) gSlots.size())
                return kOfxStatReplyDefault;
            std::vector<OfxPointD> dragDisplayPoints = gDragStartPoints.empty()
                ? gPoints : gDragStartPoints;
            if (gDragIndex >= (int) dragDisplayPoints.size())
                return kOfxStatReplyDefault;
            for (OfxPointD &point : dragDisplayPoints)
                point = shapeToDisplayDragged(point);
            // V1 has the authoritative viewer projection. Use its scale and
            // origin for screen-pixel snapping when it is available; V2 and
            // hosts without a valid projection use OFX's PixelScale instead.
            double snapScaleX = dragScale[0];
            double snapScaleY = dragScale[1];
            double snapOriginX = 0.0, snapOriginY = 0.0;
            if (gViewerProjection.valid &&
                std::isfinite(gViewerProjection.pixelScaleX) &&
                std::isfinite(gViewerProjection.pixelScaleY) &&
                gViewerProjection.pixelScaleX > 0.0 && gViewerProjection.pixelScaleY > 0.0) {
                snapScaleX = gViewerProjection.pixelScaleX;
                snapScaleY = gViewerProjection.pixelScaleY;
                snapOriginX = gViewerProjection.originX;
                snapOriginY = gViewerProjection.originY;
            }
            const bool haveSnapScaleX = std::isfinite(snapScaleX) && snapScaleX > 0.0;
            const bool haveSnapScaleY = std::isfinite(snapScaleY) && snapScaleY > 0.0;
            const double guideScaleX = haveSnapScaleX ? snapScaleX
                : (haveSnapScaleY ? snapScaleY : 1.0);
            const double guideScaleY = haveSnapScaleY ? snapScaleY
                : (haveSnapScaleX ? snapScaleX : 1.0);
            const double guideScale = std::max(guideScaleX, guideScaleY);
            const OfxPointD displayPen = snapPointToGuides(
                dragDisplayPoints, (std::size_t) gDragIndex, rawPen,
                snapScaleX, snapScaleY, 8.0 * guideScale, snapOriginX, snapOriginY);
            OfxPointD pen = displayToShapeDragged(displayPen);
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
        clearHoverInsertionAndRedraw(handle);
        uiLog("ui: penUp complete wasDragging=%d", wasDragging);
        return wasDragging ? kOfxStatOK : kOfxStatReplyDefault;
    }
    return kOfxStatReplyDefault;
}

OfxStatus overlayMainV2(const char *action, const void *handle,
                        OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs)
{
    try {
        return overlayMainImpl(action, handle, inArgs, outArgs, false);
    } catch (...) {
        return kOfxStatErrUnknown;
    }
}

OfxStatus overlayMainV1(const char *action, const void *handle,
                        OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs)
{
    try {
        return overlayMainImpl(action, handle, inArgs, outArgs, true);
    } catch (...) {
        return kOfxStatErrUnknown;
    }
}
