// ParamDefs.cpp - see ParamDefs.h (Layer 1: DEFINITIONS).
// The table below is the single source of truth for what every control is.
// Row order = Inspector order; a group row always precedes its children
// (children name it via `parent`). "secret" rows start hidden because the
// Inspector visibility rules (Inspector.cpp) can show them later.
#include "ParamDefs.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>

std::string pointParamName(int slot)
{
    char nm[16];
    snprintf(nm, sizeof(nm), "pt%d", slot);
    return nm;
}

std::string cornerRadiusParamName(int pairIndex)
{
    char nm[16];
    snprintf(nm, sizeof(nm), "crp%d", pairIndex);
    return nm;
}

namespace {

// Row factories: one call per control, arguments in the same order the old
// Inspector define* helpers took them.
ParamDef defDouble(const char *name, const char *label, double def,
                   double mn, double mx, double dmn, double dmx,
                   const char *parent = nullptr, bool secret = false)
{
    ParamDef d;
    d.name = name; d.label = label; d.kind = ParamKind::Double;
    d.parent = parent; d.secret = secret;
    d.doubleDefault = def; d.minValue = mn; d.maxValue = mx;
    d.displayMin = dmn; d.displayMax = dmx;
    return d;
}

ParamDef defBool(const char *name, const char *label, int def,
                 const char *parent = nullptr, bool secret = false)
{
    ParamDef d;
    d.name = name; d.label = label; d.kind = ParamKind::Bool;
    d.parent = parent; d.secret = secret; d.intDefault = def;
    return d;
}

ParamDef defInt(const char *name, const char *label, int def,
                const char *parent = nullptr, bool secret = false)
{
    ParamDef d;
    d.name = name; d.label = label; d.kind = ParamKind::Integer;
    d.parent = parent; d.secret = secret; d.intDefault = def;
    return d;
}

ParamDef defChoice(const char *name, const char *label,
                   std::initializer_list<const char *> options, int def,
                   bool secret = false, const char *parent = nullptr)
{
    ParamDef d;
    d.name = name; d.label = label; d.kind = ParamKind::Choice;
    d.parent = parent; d.secret = secret; d.intDefault = def;
    d.options = options;
    return d;
}

ParamDef defRGB(const char *name, const char *label, double r, double g, double b,
                const char *parent = nullptr, bool secret = false)
{
    ParamDef d;
    d.name = name; d.label = label; d.kind = ParamKind::RGB;
    d.parent = parent; d.secret = secret;
    d.rgbDefault[0] = r; d.rgbDefault[1] = g; d.rgbDefault[2] = b;
    return d;
}

ParamDef defButton(const char *name, const char *label,
                   const char *parent = nullptr, bool secret = false)
{
    ParamDef d;
    d.name = name; d.label = label; d.kind = ParamKind::Button;
    d.parent = parent; d.secret = secret;
    return d;
}

ParamDef defGroup(const char *name, const char *label, int open, bool secret = false)
{
    ParamDef d;
    d.name = name; d.label = label; d.kind = ParamKind::Group;
    d.secret = secret; d.intDefault = open;
    return d;
}

// Hidden single-line text storage (point order / shape keyframe log).
ParamDef defString(const char *name, const char *label)
{
    ParamDef d;
    d.name = name; d.label = label; d.kind = ParamKind::String;
    d.secret = true; d.persistent = true;
    return d;
}

// Apply one table row to the host. Same properties, in the same way, as the
// Inspector define* helpers this replaces.
OfxPropertySetHandle defineBase(OfxParamSetHandle ps, const char *type, const char *name,
                                const char *label, const char *parent, bool secret)
{
    OfxPropertySetHandle p = nullptr;
    gParamHost->paramDefine(ps, type, name, &p);
    gPropHost->propSetString(p, kOfxPropLabel, 0, label);
    if (parent) gPropHost->propSetString(p, kOfxParamPropParent, 0, parent);
    if (secret) gPropHost->propSetInt(p, kOfxParamPropSecret, 0, 1);
    return p;
}

void defineOne(OfxParamSetHandle ps, const ParamDef &d)
{
    switch (d.kind) {
    case ParamKind::Double: {
        OfxPropertySetHandle p = defineBase(ps, kOfxParamTypeDouble, d.name, d.label, d.parent, d.secret);
        gPropHost->propSetDouble(p, kOfxParamPropDefault, 0, d.doubleDefault);
        gPropHost->propSetDouble(p, kOfxParamPropMin, 0, d.minValue);
        gPropHost->propSetDouble(p, kOfxParamPropMax, 0, d.maxValue);
        gPropHost->propSetDouble(p, kOfxParamPropDisplayMin, 0, d.displayMin);
        gPropHost->propSetDouble(p, kOfxParamPropDisplayMax, 0, d.displayMax);
        break;
    }
    case ParamKind::Integer: {
        OfxPropertySetHandle p = defineBase(ps, kOfxParamTypeInteger, d.name, d.label, d.parent, d.secret);
        gPropHost->propSetInt(p, kOfxParamPropDefault, 0, d.intDefault);
        break;
    }
    case ParamKind::Bool: {
        OfxPropertySetHandle p = defineBase(ps, kOfxParamTypeBoolean, d.name, d.label, d.parent, d.secret);
        gPropHost->propSetInt(p, kOfxParamPropDefault, 0, d.intDefault);
        break;
    }
    case ParamKind::Choice: {
        OfxPropertySetHandle p = defineBase(ps, kOfxParamTypeChoice, d.name, d.label, d.parent, d.secret);
        int i = 0;
        for (const char *o : d.options)
            gPropHost->propSetString(p, kOfxParamPropChoiceOption, i++, o);
        gPropHost->propSetInt(p, kOfxParamPropDefault, 0, d.intDefault);
        break;
    }
    case ParamKind::RGB: {
        OfxPropertySetHandle p = defineBase(ps, kOfxParamTypeRGB, d.name, d.label, d.parent, d.secret);
        for (int dim = 0; dim < 3; ++dim) {
            gPropHost->propSetDouble(p, kOfxParamPropDefault, dim, d.rgbDefault[dim]);
            gPropHost->propSetDouble(p, kOfxParamPropMin, dim, 0.0);
            gPropHost->propSetDouble(p, kOfxParamPropMax, dim, 1.0);
            gPropHost->propSetDouble(p, kOfxParamPropDisplayMin, dim, 0.0);
            gPropHost->propSetDouble(p, kOfxParamPropDisplayMax, dim, 1.0);
        }
        break;
    }
    case ParamKind::Button:
        defineBase(ps, kOfxParamTypePushButton, d.name, d.label, d.parent, d.secret);
        break;
    case ParamKind::Group: {
        OfxPropertySetHandle p = defineBase(ps, kOfxParamTypeGroup, d.name, d.label, nullptr, d.secret);
        gPropHost->propSetInt(p, kOfxParamPropGroupOpen, 0, d.intDefault);
        break;
    }
    case ParamKind::String: {
        OfxPropertySetHandle p = defineBase(ps, kOfxParamTypeString, d.name, d.label, d.parent, d.secret);
        gPropHost->propSetString(p, kOfxParamPropStringMode, 0, kOfxParamStringIsSingleLine);
        gPropHost->propSetString(p, kOfxParamPropDefault, 0, "");
        if (d.persistent) gPropHost->propSetInt(p, kOfxParamPropPersistant, 0, 1);
        break;
    }
    }
}

// Custom corners: two corners per row, as two number boxes. Hidden until
// Custom corners is on; a row shows only if one of its two points is in the
// outline (Inspector.cpp visibility rules).
void defineCornerRadiusRows(OfxParamSetHandle ps)
{
    for (int k = 0; k < kMaxPts / 2; ++k) {
        char lb[48];
        snprintf(lb, sizeof(lb), "Radius points %d & %d (%%)", 2 * k + 1, 2 * k + 2);
        OfxPropertySetHandle rp = defineBase(ps, kOfxParamTypeDouble2D, cornerRadiusParamName(k).c_str(), lb, pname::kRadiiGroup, true);
        gPropHost->propSetString(rp, kOfxParamPropDoubleType, 0, kOfxParamDoubleTypePlain);
        for (int dim = 0; dim < 2; ++dim) {
            gPropHost->propSetDouble(rp, kOfxParamPropDefault, dim, 0.0);
            gPropHost->propSetDouble(rp, kOfxParamPropMin, dim, 0.0);
            gPropHost->propSetDouble(rp, kOfxParamPropMax, dim, 100.0);
            gPropHost->propSetDouble(rp, kOfxParamPropDisplayMin, dim, 0.0);
            gPropHost->propSetDouble(rp, kOfxParamPropDisplayMax, dim, 20.0);
        }
    }
}

// One Double2D parameter per point slot (fractions of the frame).
void definePointRows(OfxParamSetHandle ps)
{
    for (int i = 0; i < kMaxPts; ++i) {
        char lb[24];
        snprintf(lb, sizeof(lb), "Point %d", i);
        OfxPropertySetHandle sp = defineBase(ps, kOfxParamTypeDouble2D, pointParamName(i).c_str(), lb, pname::kPointsGroup, false);
        gPropHost->propSetString(sp, kOfxParamPropDoubleType, 0, kOfxParamDoubleTypePlain);
        for (int dim = 0; dim < 2; ++dim) {
            gPropHost->propSetDouble(sp, kOfxParamPropDefault, dim, 0.5);
            // Points are fractions of the frame; allow dragging a little outside it.
            gPropHost->propSetDouble(sp, kOfxParamPropMin, dim, -1.0);
            gPropHost->propSetDouble(sp, kOfxParamPropMax, dim, 2.0);
            gPropHost->propSetDouble(sp, kOfxParamPropDisplayMin, dim, 0.0);
            gPropHost->propSetDouble(sp, kOfxParamPropDisplayMax, dim, 1.0);
        }
    }
}

} // namespace

const std::vector<ParamDef> &paramDefinitions()
{
    static const std::vector<ParamDef> defs = {
        // ---- Shape -----------------------------------------------------
        // Picking a shape applies it at once. Editing a point by hand sets
        // shapeKind back to Custom (ShapeData::setShapeKindCustom).
        defChoice(pname::kShapeKind, "Shape", { "Custom", "Triangle", "Rectangle", "Circle", "Star", "Heart", "Arrow" }, 1),
        defButton(pname::kClearShape, "Clear shape"),

        // ---- Shape geometry --------------------------------------------
        // These are the original transform parameters, moved only in the
        // Inspector. Their saved-project identifiers and render maths stay
        // unchanged. Custom additionally exposes the existing point rows;
        // Circle/Heart/Star retain their existing Corner radius controls.
        defGroup (pname::kShapeGeometryGroup, "Shape geometry", 1),
        defDouble(pname::kShapeWidth, "Width (%)", 100.0, 1.0, 1000.0, 10.0, 300.0, pname::kShapeGeometryGroup),
        defDouble(pname::kShapeHeight, "Height (%)", 100.0, 1.0, 1000.0, 10.0, 300.0, pname::kShapeGeometryGroup),
        defDouble(pname::kShapeScale, "Scale (%)", 100.0, 1.0, 1000.0, 10.0, 300.0, pname::kShapeGeometryGroup),
        defDouble(pname::kShapeRotation, "Rotation (deg)", 0.0, -3600.0, 3600.0, -180.0, 180.0, pname::kShapeGeometryGroup),

        // ---- Fill ------------------------------------------------------
        // The Fill folder is hidden until the Fill checkbox is on.
        // Option order never changes: saved projects store the number, not
        // the text. New fill types go at the end.
        defBool  (pname::kFillOn, "Fill", 1),
        defGroup (pname::kFillGroup, "Fill settings", 1),
        defChoice(pname::kFillType, "Fill type", { "None", "Solid", "Linear gradient", "Radial gradient", "Angular gradient", "Diamond gradient" }, 1, false, pname::kFillGroup),
        defRGB   (pname::kFillColor, "Fill color", 0.0, 1.0, 0.0, pname::kFillGroup),
        defRGB   (pname::kFillColor2, "Gradient end color", 0.0, 0.0, 1.0, pname::kFillGroup, true),
        defDouble(pname::kGradAngle, "Gradient angle", 0.0, -3600.0, 3600.0, -180.0, 180.0, pname::kFillGroup, true),
        defDouble(pname::kShapeOpacity, "Opacity (%)", 100.0, 0.0, 100.0, 0.0, 100.0, pname::kFillGroup),

        // ---- Stroke ----------------------------------------------------
        // The Stroke folder is hidden until the Stroke checkbox is on.
        defBool  (pname::kStrokeOn, "Stroke", 0),
        defGroup (pname::kStrokeGroup, "Stroke settings", 1, true),
        defDouble(pname::kStrokeWidth, "Stroke width (%)", 0.0, 0.0, 100.0, 0.0, 5.0, pname::kStrokeGroup, true),
        defChoice(pname::kStrokeAlign, "Stroke position", { "Inside", "Center", "Outside" }, 1, true, pname::kStrokeGroup),
        defRGB   (pname::kStrokeColor, "Stroke color", 1.0, 1.0, 1.0, pname::kStrokeGroup, true),
        defDouble(pname::kStrokeOpacity, "Stroke opacity (%)", 100.0, 0.0, 100.0, 0.0, 100.0, pname::kStrokeGroup, true),

        // ---- Corner radius ---------------------------------------------
        defGroup (pname::kCornerGroup, "Corner radius", 1),
        defDouble(pname::kCornerRadius, "Corner radius (%)", 0.0, 0.0, 100.0, 0.0, 20.0, pname::kCornerGroup),
        defDouble(pname::kCornerSmoothing, "Corner smoothing (%)", 0.0, 0.0, 100.0, 0.0, 100.0, pname::kCornerGroup),
        defBool  (pname::kPerCornerRadius, "Custom corners", 0, pname::kCornerGroup),
        defButton(pname::kCopyRadius, "Copy radius to all corners", pname::kCornerGroup, true),
        defGroup (pname::kRadiiGroup, "Custom corner radii", 0, true),

        // ---- Transform ---------------------------------------------------
        defGroup (pname::kTransformGroup, "Transform", 1),
        defDouble(pname::kFeather, "Feather (%)", 0.0, 0.0, 100.0, 0.0, 20.0, pname::kTransformGroup),
        defDouble(pname::kOffsetX, "Offset X (%)", 0.0, -1000.0, 1000.0, -100.0, 100.0, pname::kTransformGroup),
        defDouble(pname::kOffsetY, "Offset Y (%)", 0.0, -1000.0, 1000.0, -100.0, 100.0, pname::kTransformGroup),

        // ---- Points ------------------------------------------------------
        defGroup(pname::kPointsGroup, "Points (advanced)", 0),

        // Auto Key: on = overlay edits write a keyframe at the current
        // frame, off = one constant. Also: on = shape keyframes blend
        // (morph) between shapes; off = the shape switches at each keyframe.
        defBool(pname::kAutoKey, "Auto Key", 1),
        // Transparent background: on = shape alone on transparent.
        // Off = the shape is drawn over the clip.
        defBool(pname::kBgTransparent, "Transparent background", 0),

        // ---- Viewer controls ---------------------------------------------
        // Viewer editing toggles and appearance settings. The three toolbar
        // buttons write the mode parameters; LOCK and button names remain
        // Inspector-only settings. Legacy Crop/Edge values remain hidden for
        // saved-project compatibility. See Overlay.cpp.
        defGroup (pname::kViewerGroup, "Viewer controls", 0),
        defBool  (pname::kResizeMode, "Resize mode", 1, pname::kViewerGroup),
        // Hidden legacy equivalent of the old Edge mode; retained for projects
        // saved before CROP was removed from the viewer UI.
        defBool  (pname::kCropMode, "Crop mode (legacy)", 0, pname::kViewerGroup, true),
        // Transform is the normal canvas mode. Point editing is opt-in so a
        // ordinary click/drag cannot accidentally change the polygon.
        defBool  (pname::kAddPointMode, "Add-point mode", 0, pname::kViewerGroup),
        // Kept for old projects: a saved Edge edit mode still enables the
        // same independent-edge behaviour as Crop mode.
        defBool  (pname::kEdgeEditMode, "Edge edit mode (legacy)", 0, pname::kViewerGroup, true),
        defBool  (pname::kLockProportions, "Lock proportions while resizing", 0, pname::kViewerGroup),
        defBool  (pname::kShowHandles, "Show viewer handles", 1, pname::kViewerGroup),
        defBool  (pname::kControllerLabels, "Show button names", 1, pname::kViewerGroup),
        defDouble(pname::kControllerSize, "Controller size (%)", 100.0, 50.0, 200.0, 50.0, 150.0, pname::kViewerGroup),
        defChoice(pname::kControllerPos, "Controller position (legacy)", { "Bottom left", "Below shape", "Above shape" }, 0, false, pname::kViewerGroup),
        defDouble(pname::kControllerOpacity, "Controller opacity (%)", 90.0, 20.0, 100.0, 20.0, 100.0, pname::kViewerGroup),

        // ---- Hidden: the overlay / shape data manages these -------------
        defString(pname::kOrder, "Order"),
        // Which preset was applied last (0 = none). Stops a repeated change
        // event from re-applying the same preset.
        defInt(pname::kShapeDone, "Shape applied", 0, nullptr, true),
        // Shape keyframes: "time:shape;time:shape;", written when a shape
        // is picked with Auto Key on.
        defString(pname::kShapeTrack, "Shape keyframes"),
        // The global Corner radius the per-corner sliders were last in
        // step with (see ShapeData::shiftCornerRadii).
        defDouble(pname::kCornerBase, "Corner base", 0.0, 0.0, 100.0, 0.0, 100.0, nullptr, true),

        // ---- Hidden leftovers, kept so old projects load -----------------
        defChoice(pname::kMorphTo, "Morph to", { "None", "Triangle", "Rectangle", "Circle", "Star", "Heart", "Arrow" }, 0, true),
        defDouble(pname::kMorphAmount, "Morph amount (%)", 0.0, 0.0, 100.0, 0.0, 100.0, nullptr, true),
        defBool  (pname::kMorphFlip, "Flip direction", 0, nullptr, true),
        defChoice(pname::kBackground, "Background", { "Source", "Transparent" }, 0, true),
        defBool  (pname::kInvertMask, "Invert", 0, nullptr, true),
        defChoice(pname::kViewMode, "View", { "Result", "Matte" }, 0, true),
        defBool  (pname::kFillCut, "Fill cut area", 0, nullptr, true),
        defChoice(pname::kStrokePosition, "Stroke position", { "Center", "Inside", "Outside" }, 0, true),
        // The old preset buttons. The Shape dropdown replaced them.
        defButton(pname::kShapeTriangle, "Triangle", nullptr, true),
        defButton(pname::kShapeRectangle, "Rectangle", nullptr, true),
        defButton(pname::kShapeCircle, "Circle", nullptr, true),
        defButton(pname::kShapeStar, "Star", nullptr, true),
    };
    return defs;
}

const ParamDef *findParamDef(const char *name)
{
    if (!name)
        return nullptr;
    for (const ParamDef &d : paramDefinitions())
        if (strcmp(d.name, name) == 0)
            return &d;
    return nullptr;
}

void defineParameters(OfxParamSetHandle ps)
{
    for (const ParamDef &d : paramDefinitions()) {
        defineOne(ps, d);
        // Generated rows belong immediately after their group, exactly
        // where the old interleaved Inspector code put them.
        if (strcmp(d.name, pname::kRadiiGroup) == 0)
            defineCornerRadiusRows(ps);
        else if (strcmp(d.name, pname::kPointsGroup) == 0)
            definePointRows(ps);
    }
}
