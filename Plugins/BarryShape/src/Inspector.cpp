// Inspector.cpp
// ---------------------------------------------------------------------------
// The Inspector's runtime half: DescribeInContext declares the clips and
// then asks Layer 1 (ParamDefs::defineParameters) to create every control.
// This file also owns SHOWING and HIDING controls while the plugin runs:
// one visibility table ("this parameter is visible when ...") below.
// Reading the values those rules use goes through Layer 2 (ParamValues),
// never the param suite directly. See ParamDefs.h for the UI structure.
// ---------------------------------------------------------------------------
#include "Inspector.h"
#include "ParamDefs.h"
#include "ParamValues.h"
#include "Fill.h"
#include "ShapeTemplates.h"
#include <map>
#include <string>
#include <vector>

namespace {

// A signature is local to an effect instance. In particular, do not use one
// global signature: Resolve can have several BarryShape instances open.
std::map<const void *, std::string> gVisSignatures;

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

int readInt(OfxParamSetHandle ps, double time, const char *name, int def)
{
    return ParamValues(ps, time).getInt(name, def);
}

} // namespace

namespace {

struct UiState {
    int  shapeKind;     // 0 Custom, 1 Triangle, 2 Rectangle, 3 Circle, 4 Star, 5 Arrow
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

bool knownShape(const UiState &s)
{
    // Invalid values hide the geometry section rather than presenting a
    // misleading preset-specific layout. Read failures use the Triangle default.
    return s.shapeKind >= 0 && s.shapeKind <= kTemplateCount;
}

const Rule kRules[] = {
    // Shape geometry. Width and Height retain their original identifiers and
    // are available for every preset and for Custom. The points folder stays
    // available for existing preset geometry, and is always available for a
    // Custom shape (including one whose points have been cleared).
    { pname::kShapeGeometryGroup, [](const UiState &s) { return knownShape(s); } },
    { pname::kShapeWidth,         [](const UiState &s) { return knownShape(s); } },
    { pname::kShapeHeight,        [](const UiState &s) { return knownShape(s); } },
    { pname::kShapeScale,         [](const UiState &s) { return knownShape(s); } },
    { pname::kShapeRotation,      [](const UiState &s) { return knownShape(s); } },
    { pname::kPointsGroup,        [](const UiState &s) { return s.shapeKind == 0 || s.hasPoints; } },

    // Fill
    { pname::kFillGroup,    [](const UiState &s) { return s.fillOn; } },
    { pname::kFillType,     [](const UiState &s) { return s.fillOn; } },
    { pname::kShapeOpacity, [](const UiState &s) { return s.fillOn && s.fillType != kFillNone; } },
    { pname::kFillColor,    [](const UiState &s) { return s.fillOn && s.fillType != kFillNone; } },
    { pname::kFillColor2,   [](const UiState &s) { return s.fillOn && s.fillType >= kFillLinear; } },
    // Radial has no direction, so no angle. Linear, angular and diamond use it.
    { pname::kGradAngle,    [](const UiState &s) { return s.fillOn && s.fillType >= kFillLinear && s.fillType != kFillRadial; } },
    // Stroke
    { pname::kStrokeGroup,  [](const UiState &s) { return s.strokeOn; } },
    { pname::kStrokeWidth,  [](const UiState &s) { return s.strokeOn; } },
    { pname::kStrokeAlign,  [](const UiState &s) { return s.strokeOn; } },
    { pname::kStrokeColor,  [](const UiState &s) { return s.strokeOn; } },
    { pname::kStrokeOpacity, [](const UiState &s) { return s.strokeOn; } },
    // Corner radii folder
    { pname::kRadiiGroup,   [](const UiState &s) { return s.perCorner && s.hasPoints; } },
    // Legacy Crop/Edge values are still read by Overlay for old projects,
    // but neither mode has a visible Inspector or viewer-toolbar control.
    { pname::kCropMode, [](const UiState &) { return false; } },
    { pname::kEdgeEditMode, [](const UiState &) { return false; } },
};

UiState readUiState(OfxParamSetHandle ps, double time, const std::vector<int> &slots)
{
    UiState s;
    s.shapeKind = readInt(ps, time, pname::kShapeKind, 1);
    s.fillOn    = readInt(ps, time, pname::kFillOn, 1) != 0;
    s.fillType  = readInt(ps, time, pname::kFillType, kFillSolid);
    s.strokeOn  = readInt(ps, time, pname::kStrokeOn, 0) != 0;
    s.perCorner = readInt(ps, time, pname::kPerCornerRadius, 0) != 0;
    s.hasPoints = !slots.empty();
    for (int i = 0; i < kMaxPts; ++i) s.used[i] = false;
    for (int sl : slots)
        if (sl >= 0 && sl < kMaxPts) s.used[sl] = true;
    return s;
}

std::string visibilitySignature(const UiState &s, const std::vector<int> &slots)
{
    std::string sig = std::to_string(s.shapeKind) + "|"
                    + (s.fillOn ? "F" : "f") + std::to_string(s.fillType)
                    + (s.strokeOn ? "S" : "s") + (s.perCorner ? "C" : "c")
                    + (s.hasPoints ? "P" : "p") + "|";
    for (int sl : slots)
        sig += std::to_string(sl) + ",";
    return sig;
}

} // namespace

void applyVisibility(OfxParamSetHandle paramSet, const std::vector<int> &slots, double time)
{
    const UiState s = readUiState(paramSet, time, slots);
    for (const Rule &r : kRules)
        setParamHidden(paramSet, r.param, !r.visible(s));
    // Generated point rows do not necessarily inherit a parent group's Secret
    // property in every host, so apply the same rule to each row explicitly.
    const bool pointsVisible = s.shapeKind == 0 || s.hasPoints;
    for (int i = 0; i < kMaxPts; ++i)
        setParamHidden(paramSet, pointParamName(i).c_str(), !pointsVisible);
    // One row per two point slots: shown only if Custom corners is on and one of its two points is in the outline.
    for (int k = 0; k < kMaxPts / 2; ++k)
        setParamHidden(paramSet, cornerRadiusParamName(k).c_str(), !(s.perCorner && (s.used[2 * k] || s.used[2 * k + 1])));
}

void syncVisibility(OfxParamSetHandle paramSet, const void *instKey,
                    const std::vector<int> &slots, double time)
{
    const UiState s = readUiState(paramSet, time, slots);
    const std::string sig = visibilitySignature(s, slots);
    // The map is keyed by the pointer, while the signature remains a string
    // so no host pointers are retained beyond the instance lifetime.
    auto it = gVisSignatures.find(instKey);
    if (it != gVisSignatures.end() && it->second == sig)
        return;
    gVisSignatures[instKey] = sig;
    applyVisibility(paramSet, slots, time);
}

void clearVisibility(const void *instKey)
{
    gVisSignatures.erase(instKey);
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

// ---------------------------------------------------------------------------
// DescribeInContext: the clips, then every parameter from the Layer 1
// table (ParamDefs.cpp - names, labels, types, defaults, ranges, groups,
// Inspector order).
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
    defineParameters(ps);

    return kOfxStatOK;
}
