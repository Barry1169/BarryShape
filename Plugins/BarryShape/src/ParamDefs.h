// ParamDefs.h
// WHAT every control is: the stable identifier of every parameter, in one
// place. These strings are stored in Resolve project files, so they are
// saved-project ABI - rename one and old projects silently lose that
// control's settings. Never rename casually; add new controls here first,
// then define them in Inspector.cpp and read/write them via ParamValues.
//
// Pattern (same separation as the ObjectRemover plugin):
//   ParamDefs   = definitions: names (here), types/defaults/groups (Inspector.cpp)
//   ParamValues = values:      read/write helpers (ParamValues.cpp)
//   Overlay     = on-screen:   drawing + input only (Overlay.cpp)
//   Plugin.cpp  = wiring:      entry point, actions, render dispatch
#pragma once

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

// Transform
constexpr const char *kTransformGroup = "transformGroup";
constexpr const char *kFeather = "feather";
constexpr const char *kOffsetX = "offsetX";
constexpr const char *kOffsetY = "offsetY";
constexpr const char *kShapeScale = "shapeScale";
constexpr const char *kShapeWidth = "shapeWidth";
constexpr const char *kShapeHeight = "shapeHeight";
constexpr const char *kShapeRotation = "shapeRotation";

// Points (advanced)
constexpr const char *kPointsGroup = "pointsGroup";

// Morph (hidden/advanced shape blending)
constexpr const char *kMorphTo = "morphTo";
constexpr const char *kMorphAmount = "morphAmount";
constexpr const char *kMorphFlip = "morphFlip";

// Viewer controls (on-screen controller panel + overlay toggles)
constexpr const char *kViewerGroup = "viewerGroup";
constexpr const char *kEdgeEditMode = "edgeEditMode";
constexpr const char *kLockProportions = "lockProportions";
constexpr const char *kShowHandles = "showHandles";
constexpr const char *kControllerLabels = "controllerLabels";
constexpr const char *kControllerSize = "controllerSize";
constexpr const char *kControllerPos = "controllerPos";
constexpr const char *kControllerOpacity = "controllerOpacity";

// Behaviour / misc
constexpr const char *kAutoKey = "autoKey";
constexpr const char *kBgTransparent = "bgTransparent";
constexpr const char *kViewMode = "viewMode";
constexpr const char *kInvertMask = "invertMask";

} // namespace pname
