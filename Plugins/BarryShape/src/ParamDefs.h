// ParamDefs.h
// ---------------------------------------------------------------------------
// LAYER 1 of the UI structure: DEFINITIONS - what every control IS.
// ---------------------------------------------------------------------------
// Every parameter's stable identifier (namespace pname below), and - in
// ParamDefs.cpp - one ParamDef row per control: name, label, type, default,
// range, display range, parent group, and whether it starts hidden. The
// table is the single source of truth; Inspector's DescribeInContext just
// calls defineParameters() here, in table order, which IS the Inspector
// order (a group row always precedes its children).
//
// The pname strings are saved-project ABI: Resolve stores them in project
// files, so renaming one silently loses that control's settings in old
// projects. Never rename; add new controls at the end of their section.
//
// The other UI layers:
//   ParamValues   = VALUES:    how controls are read/written (ParamValues.h)
//   Overlay       = VIEWPORT:  drawing + pointer input only (Overlay.cpp)
//   Plugin.cpp    = WIRING:    entry point, actions, render dispatch
//   Inspector.cpp = VISIBILITY: showing/hiding controls as checkboxes change
//
// To add a control:
//   1. Add its pname:: constant below (same string the host will store).
//   2. Add one ParamDef row in ParamDefs.cpp (section order = Inspector order).
//   3. Read/write it through ParamValues only - never call the param suite
//      directly from Overlay/Render code.
//   4. If Render needs it every frame, add a field to FrameParams (one line
//      in FrameParams.cpp). If it shows/hides other controls, add a
//      visibility Rule in Inspector.cpp.
#pragma once
#include "Host.h" // OfxParamSetHandle
#include <string>
#include <vector>

namespace pname {

// Shape
constexpr const char *kShapeKind = "shapeKind";
constexpr const char *kShapeDone = "shapeDone";
constexpr const char *kShapeTrack = "shapeTrack";
constexpr const char *kOrder = "order";          // hidden: point slot order "0,1,2"
constexpr const char *kClearShape = "clearShape";
constexpr const char *kShapeTriangle = "shapeTriangle";
constexpr const char *kShapeRectangle = "shapeRectangle";
constexpr const char *kShapeCircle = "shapeCircle";
constexpr const char *kShapeStar = "shapeStar";

// Fill
constexpr const char *kFillGroup = "fillGroup";
constexpr const char *kFillOn = "fillOn";
constexpr const char *kFillType = "fillType";
constexpr const char *kFillColor = "fillColor";
constexpr const char *kFillColor2 = "fillColor2";
constexpr const char *kGradAngle = "gradAngle";
constexpr const char *kShapeOpacity = "shapeOpacity";
constexpr const char *kFillCut = "fillCut";

// Stroke
constexpr const char *kStrokeGroup = "strokeGroup";
constexpr const char *kStrokeOn = "strokeOn";
constexpr const char *kStrokeWidth = "strokeWidth";
constexpr const char *kStrokeColor = "strokeColor";
constexpr const char *kStrokeOpacity = "strokeOpacity";
constexpr const char *kStrokeAlign = "strokeAlign";
constexpr const char *kStrokePosition = "strokePosition";

// Corners
constexpr const char *kCornerGroup = "cornerGroup";
constexpr const char *kCornerRadius = "cornerRadius";
constexpr const char *kCornerSmoothing = "cornerSmoothing";
constexpr const char *kPerCornerRadius = "perCornerRadius";
constexpr const char *kRadiiGroup = "radiiGroup";
constexpr const char *kCornerBase = "cornerBase";
constexpr const char *kCopyRadius = "copyRadius";

// Shape geometry. Width/Height keep their original saved-project names;
// the group only changes where they appear in the Inspector.
constexpr const char *kShapeGeometryGroup = "shapeGeometryGroup";
constexpr const char *kShapeWidth = "shapeWidth";
constexpr const char *kShapeHeight = "shapeHeight";

// Transform
constexpr const char *kTransformGroup = "transformGroup";
constexpr const char *kFeather = "feather";
constexpr const char *kOffsetX = "offsetX";
constexpr const char *kOffsetY = "offsetY";
constexpr const char *kShapeScale = "shapeScale";
constexpr const char *kShapeRotation = "shapeRotation";

// Points (advanced): the per-point parameters are named "pt0".."pt15"
// (pointParamName below); the per-corner radius rows are "crp0".."crp7"
// (cornerRadiusParamName below).
constexpr const char *kPointsGroup = "pointsGroup";

// Morph (hidden/advanced shape blending)
constexpr const char *kMorphTo = "morphTo";
constexpr const char *kMorphAmount = "morphAmount";
constexpr const char *kMorphFlip = "morphFlip";

// Viewer editing controls and toolbar appearance settings
constexpr const char *kViewerGroup = "viewerGroup";
// The canvas modes are stored as booleans so existing projects keep their
// values. Resize defaults on; Add Point is opt-in so normal transform drags
// do not accidentally edit the polygon. Legacy Crop/Edge values remain hidden
// for saved-project compatibility and never override Add Point.
constexpr const char *kResizeMode = "resizeMode";
constexpr const char *kCropMode = "cropMode"; // legacy, hidden in the UI
constexpr const char *kAddPointMode = "addPointMode";
// Legacy Edge edit mode remains readable for old projects. Both legacy
// Crop/Edge parameters are hidden at runtime, not deleted.
constexpr const char *kEdgeEditMode = "edgeEditMode";
constexpr const char *kLockProportions = "lockProportions";
constexpr const char *kShowHandles = "showHandles";
constexpr const char *kControllerLabels = "controllerLabels";
constexpr const char *kControllerSize = "controllerSize";
// Legacy saved-project value only. The toolbar is always viewer-fixed.
constexpr const char *kControllerPos = "controllerPos";
constexpr const char *kControllerOpacity = "controllerOpacity";

// Behaviour / misc
constexpr const char *kAutoKey = "autoKey";
constexpr const char *kBgTransparent = "bgTransparent";
constexpr const char *kViewMode = "viewMode";
constexpr const char *kInvertMask = "invertMask";
constexpr const char *kBackground = "background"; // leftover, replaced by bgTransparent; kept so old projects load

} // namespace pname

// Name of point slot i's parameter ("pt<i>"), and of corner-radius row k
// ("crp<k>", two points per row). These are generated names, so they live
// here with the other identifiers instead of as "pt%d" literals everywhere.
std::string pointParamName(int slot);
std::string cornerRadiusParamName(int pairIndex);

// ---------------------------------------------------------------------------
// The definition table. One row per named control, in Inspector order.
// ---------------------------------------------------------------------------
enum class ParamKind {
    Double,   // numeric slider/box: doubleDefault + min/max/display range
    Integer,  // whole number (hidden bookkeeping only)
    Bool,     // checkbox: intDefault 0/1
    Choice,   // dropdown: options[] stored by index; never reorder options
    RGB,      // colour: rgbDefault[3]
    Button,   // push button: no stored value
    Group,    // collapsible folder: intDefault = starts open (1) or closed (0)
    String,   // hidden text storage (order / shape keyframes), persistent
};

struct ParamDef {
    const char *name = nullptr;    // pname:: identifier (saved-project ABI)
    const char *label = nullptr;   // what the Inspector shows
    ParamKind kind = ParamKind::Double;
    const char *parent = nullptr;  // group pname:: name, or nullptr (top level)
    bool secret = false;           // hidden when the plugin starts
    bool persistent = false;       // String rows: survive in the project file
    int intDefault = 0;            // Bool/Integer/Choice default; Group: open flag
    double doubleDefault = 0.0;    // Double default
    double minValue = 0.0;
    double maxValue = 0.0;
    double displayMin = 0.0;
    double displayMax = 0.0;
    double rgbDefault[3] = { 0.0, 0.0, 0.0 }; // RGB default
    std::vector<const char *> options;        // Choice only, in dropdown order
};

// Every named control, in Inspector order (generated pt/crp rows excluded;
// defineParameters emits them right after their group rows, as before).
const std::vector<ParamDef> &paramDefinitions();

// One row by identifier, or nullptr. Lets values/render code ask "is this a
// button / what is its default" without duplicating the table.
const ParamDef *findParamDef(const char *name);

// Create every parameter on `ps` from the table (called by DescribeInContext
// via Inspector.cpp). Generated point/radius rows are emitted immediately
// after the kPointsGroup / kRadiiGroup rows, preserving the old order.
void defineParameters(OfxParamSetHandle ps);
