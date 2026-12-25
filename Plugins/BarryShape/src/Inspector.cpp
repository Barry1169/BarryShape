// Inspector.cpp
#include "Inspector.h"
#include "Fill.h"
#include <cstdio>
#include <initializer_list>

std::string gVisSig;

// ---------------------------------------------------------------------------
// Small helpers: one line per parameter instead of ten.
// The ORDER of the calls is the order in the Inspector. A group must be defined before its children.
// "secret" = hidden at the start. Anything the visibility table can hide must start hidden
// when its default state says so, otherwise Reset leaves it showing.
// ---------------------------------------------------------------------------
namespace {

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

void defineDouble(OfxParamSetHandle ps, const char *name, const char *label, double def,
                  double mn, double mx, double dmn, double dmx, const char *parent = nullptr,
                  bool secret = false)
{
    OfxPropertySetHandle p = defineBase(ps, kOfxParamTypeDouble, name, label, parent, secret);
    gPropHost->propSetDouble(p, kOfxParamPropDefault, 0, def);
    gPropHost->propSetDouble(p, kOfxParamPropMin, 0, mn);
    gPropHost->propSetDouble(p, kOfxParamPropMax, 0, mx);
    gPropHost->propSetDouble(p, kOfxParamPropDisplayMin, 0, dmn);
    gPropHost->propSetDouble(p, kOfxParamPropDisplayMax, 0, dmx);
}

void defineBool(OfxParamSetHandle ps, const char *name, const char *label, int def,
                const char *parent = nullptr, bool secret = false)
{
    OfxPropertySetHandle p = defineBase(ps, kOfxParamTypeBoolean, name, label, parent, secret);
    gPropHost->propSetInt(p, kOfxParamPropDefault, 0, def);
}

void defineChoice(OfxParamSetHandle ps, const char *name, const char *label,
                  std::initializer_list<const char *> options, int def, bool secret = false,
                  const char *parent = nullptr)
{
    OfxPropertySetHandle p = defineBase(ps, kOfxParamTypeChoice, name, label, parent, secret);
    int i = 0;
    for (const char *o : options)
        gPropHost->propSetString(p, kOfxParamPropChoiceOption, i++, o);
    gPropHost->propSetInt(p, kOfxParamPropDefault, 0, def);
}

void defineRGB(OfxParamSetHandle ps, const char *name, const char *label, double r, double g, double b,
               const char *parent = nullptr, bool secret = false)
{
    OfxPropertySetHandle p = defineBase(ps, kOfxParamTypeRGB, name, label, parent, secret);
    const double def[3] = { r, g, b };
    for (int d = 0; d < 3; ++d) {
        gPropHost->propSetDouble(p, kOfxParamPropDefault, d, def[d]);
        gPropHost->propSetDouble(p, kOfxParamPropMin, d, 0.0);
        gPropHost->propSetDouble(p, kOfxParamPropMax, d, 1.0);
        gPropHost->propSetDouble(p, kOfxParamPropDisplayMin, d, 0.0);
        gPropHost->propSetDouble(p, kOfxParamPropDisplayMax, d, 1.0);
    }
}

void defineButton(OfxParamSetHandle ps, const char *name, const char *label,
                  const char *parent = nullptr, bool secret = false)
{
    defineBase(ps, kOfxParamTypePushButton, name, label, parent, secret);
}

void defineGroup(OfxParamSetHandle ps, const char *name, const char *label, int open, bool secret = false)
{
    OfxPropertySetHandle p = defineBase(ps, kOfxParamTypeGroup, name, label, nullptr, secret);
    gPropHost->propSetInt(p, kOfxParamPropGroupOpen, 0, open);
}

// Show or hide one parameter while the plugin runs (the Secret property).
void setParamHidden(OfxParamSetHandle paramSet, const char *name, bool hidden)
{
    OfxParamHandle h = nullptr;
    if (gParamHost->paramGetHandle(paramSet, name, &h, nullptr) != kOfxStatOK || !h)
        return;
    OfxPropertySetHandle props = nullptr;
    if (gParamHost->paramGetPropertySet(h, &props) != kOfxStatOK || !props)
        return;
    gPropHost->propSetInt(props, kOfxParamPropSecret, 0, hidden ? 1 : 0);
}

int readInt(OfxParamSetHandle ps, const char *name, int def)
{
    OfxParamHandle h = nullptr;
    int v = def;
    if (gParamHost->paramGetHandle(ps, name, &h, nullptr) == kOfxStatOK && h)
        gParamHost->paramGetValueAtTime(h, 0.0, &v);
    return v;
}

} // namespace

// ---------------------------------------------------------------------------
// Visibility rules. ONE table: "this parameter is visible when ...".
// To hide or show a new control, add one row.
// ---------------------------------------------------------------------------
namespace {

struct UiState {
    bool fillOn;
    int  fillType;      // 0 None, 1 Solid, 2 Linear, 3 Radial, 4 Angular, 5 Diamond
    bool strokeOn;
    bool perCorner;
    bool hasPoints;
    bool used[kMaxPts]; // slot is in the outline
};

struct Rule {
    const char *param;
    bool (*visible)(const UiState &);
};

const Rule kRules[] = {
    // Fill
    { "fillGroup",    [](const UiState &s) { return s.fillOn; } },
    { "fillType",     [](const UiState &s) { return s.fillOn; } },
    { "shapeOpacity", [](const UiState &s) { return s.fillOn && s.fillType != kFillNone; } },
    { "fillColor",    [](const UiState &s) { return s.fillOn && s.fillType != kFillNone; } },
    { "fillColor2",   [](const UiState &s) { return s.fillOn && s.fillType >= kFillLinear; } },
    // Radial has no direction, so no angle. Linear, angular and diamond use it.
    { "gradAngle",    [](const UiState &s) { return s.fillOn && s.fillType >= kFillLinear && s.fillType != kFillRadial; } },
    // Stroke
    { "strokeGroup",  [](const UiState &s) { return s.strokeOn; } },
    { "strokeWidth",  [](const UiState &s) { return s.strokeOn; } },
    { "strokeAlign",  [](const UiState &s) { return s.strokeOn; } },
    { "strokeColor",  [](const UiState &s) { return s.strokeOn; } },
    { "strokeOpacity", [](const UiState &s) { return s.strokeOn; } },
    // Corner radii folder
    { "radiiGroup",   [](const UiState &s) { return s.perCorner && s.hasPoints; } },
};

UiState readUiState(OfxParamSetHandle ps, const std::vector<int> &slots)
{
    UiState s;
    s.fillOn    = readInt(ps, "fillOn", 1) != 0;
    s.fillType  = readInt(ps, "fillType", kFillSolid);
    s.strokeOn  = readInt(ps, "strokeOn", 0) != 0;
    s.perCorner = readInt(ps, "perCornerRadius", 0) != 0;
    s.hasPoints = !slots.empty();
    for (int i = 0; i < kMaxPts; ++i) s.used[i] = false;
    for (int sl : slots)
        if (sl >= 0 && sl < kMaxPts) s.used[sl] = true;
    return s;
}

} // namespace

void applyVisibility(OfxParamSetHandle paramSet, const std::vector<int> &slots)
{
    const UiState s = readUiState(paramSet, slots);
    for (const Rule &r : kRules)
        setParamHidden(paramSet, r.param, !r.visible(s));
    // One row per two point slots: shown only if Custom corners is on and one of its two points is in the outline.
    for (int k = 0; k < kMaxPts / 2; ++k) {
        char nm[16];
        snprintf(nm, sizeof(nm), "crp%d", k);
        setParamHidden(paramSet, nm, !(s.perCorner && (s.used[2 * k] || s.used[2 * k + 1])));
    }
}

void setGroupOpen(OfxParamSetHandle paramSet, const char *name, bool open)
{
    OfxParamHandle h = nullptr;
    if (gParamHost->paramGetHandle(paramSet, name, &h, nullptr) != kOfxStatOK || !h)
        return;
    OfxPropertySetHandle props = nullptr;
    if (gParamHost->paramGetPropertySet(h, &props) != kOfxStatOK || !props)
        return;
    gPropHost->propSetInt(props, kOfxParamPropGroupOpen, 0, open ? 1 : 0);
}

void syncVisibility(OfxParamSetHandle paramSet, const void *instKey, const std::vector<int> &slots)
{
    const UiState s = readUiState(paramSet, slots);
    std::string sig = std::to_string((unsigned long long)(size_t) instKey) + "|"
                    + (s.fillOn ? "F" : "f") + std::to_string(s.fillType)
                    + (s.strokeOn ? "S" : "s") + (s.perCorner ? "C" : "c") + "|";
    for (int sl : slots)
        sig += std::to_string(sl) + ",";
    if (sig == gVisSig)
        return;
    gVisSig = sig;
    applyVisibility(paramSet, slots);
}

// ---------------------------------------------------------------------------
// DescribeInContext. Inspector order, top to bottom:
//   Shape, Fill, Stroke, Transform, Corner radius, Points, then hidden leftovers.
// ---------------------------------------------------------------------------
OfxStatus describeInContext(OfxImageEffectHandle effect, OfxPropertySetHandle /*inArgs*/)
{
    if (!gEffectHost || !gPropHost || !gParamHost)
        return kOfxStatErrMissingHostFeature;

    OfxPropertySetHandle clipProps;

    // The output clip: we produce RGBA.
    gEffectHost->clipDefine(effect, kOfxImageEffectOutputClipName, &clipProps);
    gPropHost->propSetString(clipProps, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);

    // The source clip: we accept RGBA.
    gEffectHost->clipDefine(effect, kOfxImageEffectSimpleSourceClipName, &clipProps);
    gPropHost->propSetString(clipProps, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);

    OfxParamSetHandle ps = nullptr;
    gEffectHost->getParamSet(effect, &ps);

    // ---- Shape ----------------------------------------------------------
    // Picking a shape applies it at once. Editing a point by hand sets this back to Custom.
    defineChoice(ps, "shapeKind", "Shape", { "Custom", "Triangle", "Rectangle", "Circle", "Star", "Heart", "Arrow" }, 1);   // default: Triangle
    defineButton(ps, "clearShape", "Clear shape");

    // ---- Fill -----------------------------------------------------------
    // The Fill folder is hidden until the Fill checkbox is on.
    // Option order never changes: saved projects store the number, not the text. New types go at the end.
    defineBool  (ps, "fillOn", "Fill", 1);
    defineGroup (ps, "fillGroup", "Fill settings", 1);
    defineChoice(ps, "fillType",   "Fill type", { "None", "Solid", "Linear gradient", "Radial gradient", "Angular gradient", "Diamond gradient" }, 1, false, "fillGroup");
    defineRGB   (ps, "fillColor",  "Fill color",         0.0, 1.0, 0.0, "fillGroup");
    defineRGB   (ps, "fillColor2", "Gradient end color", 0.0, 0.0, 1.0, "fillGroup", true);   // shown for Gradient only
    defineDouble(ps, "gradAngle",  "Gradient angle", 0.0, -3600.0, 3600.0, -180.0, 180.0, "fillGroup", true);   // shown for Gradient only
    defineDouble(ps, "shapeOpacity", "Opacity (%)", 100.0, 0.0, 100.0, 0.0, 100.0, "fillGroup");

    // ---- Stroke ---------------------------------------------------------
    // The Stroke folder is hidden until the Stroke checkbox is on.
    defineBool  (ps, "strokeOn", "Stroke", 0);
    defineGroup (ps, "strokeGroup", "Stroke settings", 1, true);
    defineDouble(ps, "strokeWidth", "Stroke width (%)", 0.0, 0.0, 100.0, 0.0, 5.0, "strokeGroup", true);
    defineChoice(ps, "strokeAlign", "Stroke position", { "Inside", "Center", "Outside" }, 1, true, "strokeGroup");
    defineRGB   (ps, "strokeColor", "Stroke color", 1.0, 1.0, 1.0, "strokeGroup", true);
    defineDouble(ps, "strokeOpacity", "Stroke opacity (%)", 100.0, 0.0, 100.0, 0.0, 100.0, "strokeGroup", true);

    // ---- Corner radius --------------------------------------------------
    defineGroup (ps, "cornerGroup", "Corner radius", 1);
    defineDouble(ps, "cornerRadius", "Corner radius (%)", 0.0, 0.0, 100.0, 0.0, 20.0, "cornerGroup");
    defineDouble(ps, "cornerSmoothing", "Corner smoothing (%)", 0.0, 0.0, 100.0, 0.0, 100.0, "cornerGroup");
    defineBool  (ps, "perCornerRadius", "Custom corners", 0, "cornerGroup");
    defineButton(ps, "copyRadius", "Copy radius to all corners", "cornerGroup", true);   // hidden: ticking Custom corners copies the radius now

    // Custom corners: two corners per row, as two number boxes. Hidden until Custom corners is on;
    // a row shows only if one of its two points is in the outline.
    defineGroup(ps, "radiiGroup", "Custom corner radii", 0, true);
    for (int k = 0; k < kMaxPts / 2; ++k) {
        char nm[16], lb[48];
        snprintf(nm, sizeof(nm), "crp%d", k);
        snprintf(lb, sizeof(lb), "Radius points %d & %d (%%)", 2 * k + 1, 2 * k + 2);
        OfxPropertySetHandle rp = defineBase(ps, kOfxParamTypeDouble2D, nm, lb, "radiiGroup", true);
        gPropHost->propSetString(rp, kOfxParamPropDoubleType, 0, kOfxParamDoubleTypePlain);
        for (int d = 0; d < 2; ++d) {
            gPropHost->propSetDouble(rp, kOfxParamPropDefault, d, 0.0);
            gPropHost->propSetDouble(rp, kOfxParamPropMin, d, 0.0);
            gPropHost->propSetDouble(rp, kOfxParamPropMax, d, 100.0);
            gPropHost->propSetDouble(rp, kOfxParamPropDisplayMin, d, 0.0);
            gPropHost->propSetDouble(rp, kOfxParamPropDisplayMax, d, 20.0);
        }
    }

    // ---- Transform ------------------------------------------------------
    defineGroup(ps, "transformGroup", "Transform", 1);
    defineDouble(ps, "feather",       "Feather (%)",   0.0,   0.0,  100.0,    0.0,  20.0, "transformGroup");
    defineDouble(ps, "offsetX",       "Offset X (%)",  0.0, -1000.0, 1000.0, -100.0, 100.0, "transformGroup");
    defineDouble(ps, "offsetY",       "Offset Y (%)",  0.0, -1000.0, 1000.0, -100.0, 100.0, "transformGroup");
    defineDouble(ps, "shapeScale",    "Scale (%)",   100.0,    1.0, 1000.0,   10.0, 300.0, "transformGroup");
    defineDouble(ps, "shapeWidth",    "Width (%)",   100.0,    1.0, 1000.0,   10.0, 300.0, "transformGroup");
    defineDouble(ps, "shapeHeight",   "Height (%)",  100.0,    1.0, 1000.0,   10.0, 300.0, "transformGroup");
    defineDouble(ps, "shapeRotation", "Rotation (deg)", 0.0, -3600.0, 3600.0, -180.0, 180.0, "transformGroup");

    // ---- Points ---------------------------------------------------------
    defineGroup(ps, "pointsGroup", "Points (advanced)", 0);
    for (int i = 0; i < kMaxPts; ++i) {
        char nm[16], lb[24];
        snprintf(nm, sizeof(nm), "pt%d", i);
        snprintf(lb, sizeof(lb), "Point %d", i);
        OfxPropertySetHandle sp = defineBase(ps, kOfxParamTypeDouble2D, nm, lb, "pointsGroup", false);
        gPropHost->propSetString(sp, kOfxParamPropDoubleType, 0, kOfxParamDoubleTypePlain);
        for (int d = 0; d < 2; ++d) {
            gPropHost->propSetDouble(sp, kOfxParamPropDefault, d, 0.5);
            // Points are fractions of the frame; allow dragging a little outside it.
            gPropHost->propSetDouble(sp, kOfxParamPropMin, d, -1.0);
            gPropHost->propSetDouble(sp, kOfxParamPropMax, d, 2.0);
            gPropHost->propSetDouble(sp, kOfxParamPropDisplayMin, d, 0.0);
            gPropHost->propSetDouble(sp, kOfxParamPropDisplayMax, d, 1.0);
        }
    }

    // Auto Key: on = overlay edits write a keyframe at the current frame, off = one constant.
    // Auto Key on = shape keyframes blend (morph) between shapes. Off = the shape switches at each keyframe.
    defineBool(ps, "autoKey", "Auto Key", 1);

    // Transparent background: on = the shape alone on transparent. Off = the shape is drawn over the clip.
    defineBool(ps, "bgTransparent", "Transparent background", 0);

    // ---- Viewer controls --------------------------------------------------
    // Everything about the on-screen controller: the three mode toggles are
    // also the buttons on the little bar in the viewer (bottom-left by
    // default), and the sliders below adjust that bar itself. See Overlay.cpp.
    // Edge edit mode: on = dragging near an edge in the viewer moves that whole
    // edge. Off = holding Ctrl while dragging does the same thing temporarily.
    defineGroup(ps, "viewerGroup", "Viewer controls", 0);
    defineBool(ps, "edgeEditMode", "Edge edit mode", 0, "viewerGroup");
    defineBool(ps, "lockProportions", "Lock proportions while resizing", 0, "viewerGroup");
    defineBool(ps, "showHandles", "Show viewer handles", 1, "viewerGroup");
    defineBool(ps, "controllerLabels", "Show button names", 1, "viewerGroup");
    defineDouble(ps, "controllerSize", "Controller size (%)", 100.0, 50.0, 200.0, 50.0, 150.0, "viewerGroup");
    defineChoice(ps, "controllerPos", "Controller position",
                 { "Bottom left", "Below shape", "Above shape" }, 0, false, "viewerGroup");
    defineDouble(ps, "controllerOpacity", "Controller opacity (%)", 90.0, 20.0, 100.0, 20.0, 100.0, "viewerGroup");

    // ---- Hidden: the overlay manages these ------------------------------
    // Order: which slots make the outline, in order, for example "0,1,2".
    {
        OfxPropertySetHandle op = defineBase(ps, kOfxParamTypeString, "order", "Order", nullptr, true);
        gPropHost->propSetString(op, kOfxParamPropStringMode, 0, kOfxParamStringIsSingleLine);
        gPropHost->propSetString(op, kOfxParamPropDefault, 0, "");
        gPropHost->propSetInt(op, kOfxParamPropPersistant, 0, 1);
    }

    // Which preset was applied last (0 = none). Stops a repeated change event from re-applying it.
    {
        OfxPropertySetHandle dp = defineBase(ps, kOfxParamTypeInteger, "shapeDone", "Shape applied", nullptr, true);
        gPropHost->propSetInt(dp, kOfxParamPropDefault, 0, 0);
    }

    // Shape keyframes: "time:shape;time:shape;", written when a shape is picked with Auto Key on.
    {
        OfxPropertySetHandle tp = defineBase(ps, kOfxParamTypeString, "shapeTrack", "Shape keyframes", nullptr, true);
        gPropHost->propSetString(tp, kOfxParamPropStringMode, 0, kOfxParamStringIsSingleLine);
        gPropHost->propSetString(tp, kOfxParamPropDefault, 0, "");
        gPropHost->propSetInt(tp, kOfxParamPropPersistant, 0, 1);
    }

    // The global Corner radius the per-corner sliders were last in step with (see shiftCornerRadii).
    defineDouble(ps, "cornerBase", "Corner base", 0.0, 0.0, 100.0, 0.0, 100.0, nullptr, true);

    // ---- Hidden leftovers, kept so old projects load --------------------
    defineChoice(ps, "morphTo", "Morph to", { "None", "Triangle", "Rectangle", "Circle", "Star", "Heart", "Arrow" }, 0, true);   // removed feature, kept so old projects load
    defineDouble(ps, "morphAmount", "Morph amount (%)", 0.0, 0.0, 100.0, 0.0, 100.0, nullptr, true);
    defineBool  (ps, "morphFlip", "Flip direction", 0, nullptr, true);
    defineChoice(ps, "background", "Background", { "Source", "Transparent" }, 0, true);   // replaced by bgTransparent
    defineBool  (ps, "invertMask", "Invert", 0, nullptr, true);
    defineChoice(ps, "viewMode", "View", { "Result", "Matte" }, 0, true);
    defineBool  (ps, "fillCut", "Fill cut area", 0, nullptr, true);
    defineChoice(ps, "strokePosition", "Stroke position", { "Center", "Inside", "Outside" }, 0, true);   // old order
    // The old preset buttons. The Shape dropdown replaced them.
    defineButton(ps, "shapeTriangle",  "Triangle",  nullptr, true);
    defineButton(ps, "shapeRectangle", "Rectangle", nullptr, true);
    defineButton(ps, "shapeCircle",    "Circle",    nullptr, true);
    defineButton(ps, "shapeStar",      "Star",      nullptr, true);

    return kOfxStatOK;
}
